// Test-only inspection helpers shared by the checkpoint suite and example.
//
// The engine intentionally keeps state internals private. Instead of adding
// diagnostic methods to the public API, this header declares a friend struct
// (AnimationCheckpointTestAccess) that the checkpoint sources grant access to,
// and defines it here so the tests can assert on real runtime data: state
// bookkeeping, pending event queues and deform buffers.
#ifndef ANIMATION_CHECKPOINT_PROBE_H
#define ANIMATION_CHECKPOINT_PROBE_H

#include "task_support/headless.h"
#include "dragonBones/animation/AnimationCheckpoint.h"
#include "dragonBones/animation/AnimationState.h"
#include "dragonBones/animation/BaseTimelineState.h"
#include "dragonBones/animation/TimelineState.h"
#include "dragonBones/armature/Armature.h"
#include "dragonBones/armature/DeformVertices.h"
#include "dragonBones/event/EventObject.h"

#include <cmath>
#include <string>
#include <vector>

namespace dragonBones
{
struct AnimationCheckpointTestAccess
{
    static std::vector<std::string> pendingEvents(Armature* armature)
    {
        std::vector<std::string> result;
        if (armature == nullptr || armature->_dragonBones == nullptr)
        {
            return result;
        }

        for (const auto event : armature->_dragonBones->_events)
        {
            if (event == nullptr || event->armature != armature)
            {
                continue;
            }

            std::string text = event->type + ":" + event->name;
            if (event->animationState != nullptr)
            {
                text += "@" + event->animationState->name;
            }
            result.push_back(text);
        }

        return result;
    }

    static const std::vector<AnimationState*>& states(Armature* armature)
    {
        return armature->getAnimation()->_animationStates;
    }

    static bool isFadingIn(const AnimationState* state)
    {
        return state->_fadeState < 0;
    }

    static bool isFadingOut(const AnimationState* state)
    {
        return state->_fadeState > 0;
    }

    static float fadeProgress(const AnimationState* state)
    {
        return state->_fadeProgress;
    }

    static float weight(const AnimationState* state)
    {
        return state->weight;
    }

    static unsigned layer(const AnimationState* state)
    {
        return state->layer;
    }

    static unsigned playTimes(const AnimationState* state)
    {
        return state->playTimes;
    }

    static bool isPaused(const AnimationState* state)
    {
        return (state->_playheadState & 2) == 0;
    }

    static float timeScale(const AnimationState* state)
    {
        return state->timeScale;
    }

    static bool hasBoneMask(const AnimationState* state, const std::string& boneName)
    {
        return state->containsBoneMask(boneName);
    }

    static float animationTimeScale(Armature* armature)
    {
        return armature->getAnimation()->timeScale;
    }
};
} // namespace dragonBones

namespace probe
{
using namespace dragonBones;

inline bool closeEnough(float a, float b, float epsilon = 2e-4f)
{
    return std::fabs(a - b) <= epsilon;
}

inline bool closeMatrix(const Matrix& a, const Matrix& b, float epsilon = 2e-4f)
{
    return closeEnough(a.a, b.a, epsilon) && closeEnough(a.b, b.b, epsilon) &&
        closeEnough(a.c, b.c, epsilon) && closeEnough(a.d, b.d, epsilon) &&
        closeEnough(a.tx, b.tx, epsilon) && closeEnough(a.ty, b.ty, epsilon);
}

inline std::vector<std::string> eventsOf(Armature* armature)
{
    return static_cast<headless::Proxy*>(armature->getProxy())->events;
}

inline void clearEvents(Armature* armature)
{
    static_cast<headless::Proxy*>(armature->getProxy())->events.clear();
}

// A comparable snapshot of everything the assertions care about.
struct Snapshot
{
    std::vector<std::string> boneNames;
    std::vector<Matrix> boneMatrices;
    std::vector<Transform> bonePoses;
    std::vector<std::string> slotNames;
    std::vector<int> slotDisplays;
    std::vector<ColorTransform> slotColors;
    std::vector<Matrix> slotMatrices;
    std::vector<int> slotZOrders;
    std::vector<std::vector<float>> deforms;
    std::vector<std::string> stateOrder;
    std::vector<float> stateTimes;
    std::vector<float> stateWeights;
    std::vector<float> stateFades;

    bool samePose(const Snapshot& other) const
    {
        if (boneNames != other.boneNames || slotNames != other.slotNames ||
            slotDisplays != other.slotDisplays || slotZOrders != other.slotZOrders ||
            deforms.size() != other.deforms.size())
        {
            return false;
        }

        for (std::size_t i = 0; i < boneMatrices.size(); ++i)
        {
            if (!closeMatrix(boneMatrices[i], other.boneMatrices[i]))
            {
                return false;
            }
            if (!closeEnough(bonePoses[i].x, other.bonePoses[i].x) ||
                !closeEnough(bonePoses[i].y, other.bonePoses[i].y) ||
                !closeEnough(bonePoses[i].rotation, other.bonePoses[i].rotation) ||
                !closeEnough(bonePoses[i].scaleX, other.bonePoses[i].scaleX) ||
                !closeEnough(bonePoses[i].scaleY, other.bonePoses[i].scaleY))
            {
                return false;
            }
        }

        for (std::size_t i = 0; i < slotMatrices.size(); ++i)
        {
            if (!closeMatrix(slotMatrices[i], other.slotMatrices[i]))
            {
                return false;
            }
            const auto& a = slotColors[i];
            const auto& b = other.slotColors[i];
            if (!closeEnough(a.alphaMultiplier, b.alphaMultiplier) ||
                !closeEnough(a.redMultiplier, b.redMultiplier) ||
                !closeEnough(a.greenMultiplier, b.greenMultiplier) ||
                !closeEnough(a.blueMultiplier, b.blueMultiplier) ||
                a.alphaOffset != b.alphaOffset || a.redOffset != b.redOffset ||
                a.greenOffset != b.greenOffset || a.blueOffset != b.blueOffset)
            {
                return false;
            }
        }

        for (std::size_t i = 0; i < deforms.size(); ++i)
        {
            if (deforms[i].size() != other.deforms[i].size())
            {
                return false;
            }
            for (std::size_t j = 0; j < deforms[i].size(); ++j)
            {
                if (!closeEnough(deforms[i][j], other.deforms[i][j]))
                {
                    return false;
                }
            }
        }

        return true;
    }

    bool sameStates(const Snapshot& other) const
    {
        if (stateOrder != other.stateOrder || stateTimes.size() != other.stateTimes.size() ||
            stateWeights.size() != other.stateWeights.size() || stateFades.size() != other.stateFades.size())
        {
            return false;
        }

        for (std::size_t i = 0; i < stateTimes.size(); ++i)
        {
            if (!closeEnough(stateTimes[i], other.stateTimes[i], 5e-4f) ||
                !closeEnough(stateWeights[i], other.stateWeights[i]) ||
                !closeEnough(stateFades[i], other.stateFades[i]))
            {
                return false;
            }
        }

        return true;
    }
};

inline Snapshot snapshot(Armature* armature)
{
    Snapshot result;

    for (const auto bone : armature->getBones())
    {
        result.boneNames.push_back(bone->getName());
        result.boneMatrices.push_back(bone->globalTransformMatrix);
        result.bonePoses.push_back(bone->animationPose);
    }

    for (const auto slot : armature->getSlots())
    {
        result.slotNames.push_back(slot->getName());
        result.slotDisplays.push_back(slot->getDisplayIndex());
        result.slotColors.push_back(slot->_colorTransform);
        result.slotMatrices.push_back(slot->globalTransformMatrix);
        result.slotZOrders.push_back(slot->_zOrder);
        if (slot->_deformVertices != nullptr)
        {
            result.deforms.push_back(slot->_deformVertices->vertices);
        }
        else
        {
            result.deforms.push_back(std::vector<float>());
        }
    }

    for (const auto state : armature->getAnimation()->getStates())
    {
        result.stateOrder.push_back(state->name + "#" + std::to_string(state->layer));
        result.stateTimes.push_back(state->getCurrentTime());
        result.stateWeights.push_back(state->weight);
        result.stateFades.push_back(state->_fadeProgress);
    }

    return result;
}
} // namespace probe

#endif // ANIMATION_CHECKPOINT_PROBE_H
