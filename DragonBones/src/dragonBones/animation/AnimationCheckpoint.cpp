/**
 * The MIT License (MIT)
 *
 * Copyright (c) 2012-2018 DragonBones team and other contributors
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
 * FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */
#include "AnimationCheckpoint.h"

#include "Animation.h"
#include "AnimationState.h"
#include "BaseTimelineState.h"
#include "TimelineState.h"
#include "../armature/Armature.h"
#include "../armature/Bone.h"
#include "../armature/Slot.h"
#include "../armature/Constraint.h"
#include "../armature/DeformVertices.h"
#include "../core/BaseObject.h"
#include "../event/EventObject.h"
#include "../model/AnimationData.h"
#include "../model/ArmatureData.h"
#include "../model/DisplayData.h"
#include "../model/DragonBonesData.h"
#include "../model/UserData.h"

#include <algorithm>
#include <limits>

DRAGONBONES_NAMESPACE_BEGIN

namespace
{
enum TimelineKind
{
    KindAction = 0,
    KindZOrder = 1,
    KindBoneAll = 2,
    KindBoneTranslate = 3,
    KindBoneRotate = 4,
    KindBoneScale = 5,
    KindSlotDisplay = 6,
    KindSlotColor = 7,
    KindSlotDeform = 8
};

enum PoseOwnerKind
{
    PoseBone = 0,
    PoseSlot = 1
};

struct TimelineRec
{
    int kind;
    std::string owner;
    std::string parentOwner;
    TimelineData* timelineData;
    unsigned vertexOffset;

    int playState;
    int currentPlayTimes;
    float currentTime;

    int tweenState;
    unsigned frameRate;
    unsigned frameValueOffset;
    unsigned frameCount;
    unsigned frameOffset;
    int frameIndex;
    float frameRateR;
    float position;
    float duration;
    float timeScale;
    float timeOffset;

    int tweenType;
    unsigned curveCount;
    float framePosition;
    float frameDurationR;
    float tweenProgress;
    float tweenEasing;

    bool colorDirty;
    int colorCurrent[8];
    int colorDelta[8];
    float colorResult[8];

    bool deformDirty;
    unsigned deformFrameFloatOffset;
    unsigned deformCount;
    unsigned deformValueCount;
    unsigned deformValueOffset;
    std::vector<float> deformCurrent;
    std::vector<float> deformDelta;
    std::vector<float> deformResult;

    TimelineRec() :
        kind(KindAction),
        timelineData(nullptr),
        vertexOffset(0),
        playState(-1),
        currentPlayTimes(-1),
        currentTime(-1.0f),
        tweenState(0),
        frameRate(0),
        frameValueOffset(0),
        frameCount(0),
        frameOffset(0),
        frameIndex(-1),
        frameRateR(0.0f),
        position(0.0f),
        duration(0.0f),
        timeScale(1.0f),
        timeOffset(0.0f),
        tweenType(0),
        curveCount(0),
        framePosition(0.0f),
        frameDurationR(0.0f),
        tweenProgress(0.0f),
        tweenEasing(0.0f),
        colorDirty(false),
        deformDirty(false),
        deformFrameFloatOffset(0),
        deformCount(0),
        deformValueCount(0),
        deformValueOffset(0)
    {
        for (int i = 0; i < 8; ++i)
        {
            colorCurrent[i] = 0;
            colorDelta[i] = 0;
            colorResult[i] = 0.0f;
        }
    }
};

struct BonePoseRec
{
    std::string name;
    Transform current;
    Transform delta;
    Transform result;
};

struct PoseRef
{
    int ownerKind;
    int index;
};

struct StateRec
{
    std::string name;
    std::string group;
    std::string animationName;
    AnimationData* animationData;

    bool actionEnabled;
    bool additiveBlending;
    bool displayControl;
    bool resetToPose;
    unsigned playTimes;
    unsigned layer;
    float timeScale;
    float weight;
    float autoFadeOutTime;
    float fadeTotalTime;

    int playheadState;
    int fadeState;
    int subFadeState;
    float position;
    float duration;
    float fadeProgress;
    float weightResult;
    float fadeTime;
    float time;
    unsigned timelineDirty;

    std::vector<std::string> boneMask;
    bool hasActionTimeline;
    TimelineRec actionTimeline;
    bool hasZOrderTimeline;
    TimelineRec zOrderTimeline;
    std::vector<TimelineRec> boneTimelines;
    std::vector<TimelineRec> slotTimelines;
    std::vector<PoseRef> poseRefs;
    std::vector<BonePoseRec> bonePoses;

    StateRec() :
        animationData(nullptr),
        actionEnabled(false),
        additiveBlending(false),
        displayControl(false),
        resetToPose(false),
        playTimes(1),
        layer(0),
        timeScale(1.0f),
        weight(1.0f),
        autoFadeOutTime(0.0f),
        fadeTotalTime(0.0f),
        playheadState(0),
        fadeState(-1),
        subFadeState(-1),
        position(0.0f),
        duration(0.0f),
        fadeProgress(0.0f),
        weightResult(0.0f),
        fadeTime(0.0f),
        time(0.0f),
        timelineDirty(2),
        hasActionTimeline(false),
        hasZOrderTimeline(false)
    {}
};

struct BoneRec
{
    std::string name;
    Transform animationPose;
    Transform offset;
    int offsetMode;
    Matrix globalTransformMatrix;
    Transform global;
    bool transformDirty;
    bool childrenTransformDirty;
    bool localDirty;
    bool hasConstraint;
    bool visible;
    bool globalDirty;
    BlendState blendState;

    BoneRec() :
        offsetMode(0),
        transformDirty(false),
        childrenTransformDirty(false),
        localDirty(true),
        hasConstraint(false),
        visible(true),
        globalDirty(false)
    {
        blendState.clear();
    }
};

struct SlotRec
{
    std::string name;
    std::string displayController;
    int displayIndex;
    int animationDisplayIndex;
    int zOrder;
    bool displayDirty;
    bool zOrderDirty;
    bool visibleDirty;
    bool blendModeDirty;
    bool transformDirty;
    bool colorDirty;
    bool visible;
    int blendMode;
    float pivotX;
    float pivotY;
    Matrix globalTransformMatrix;
    Matrix localMatrix;
    Transform global;
    Transform offset;
    bool globalDirty;
    ColorTransform colorTransform;
    void* display;
    std::vector<std::pair<void*, DisplayType>> displayList;
    bool hasDeformVertices;
    const VerticesData* verticesData;
    bool verticesDirty;
    std::vector<float> vertices;
    std::vector<std::string> deformBoneNames;

    SlotRec() :
        displayIndex(-1),
        animationDisplayIndex(-1),
        zOrder(0),
        displayDirty(false),
        zOrderDirty(false),
        visibleDirty(false),
        blendModeDirty(false),
        transformDirty(false),
        colorDirty(false),
        visible(true),
        blendMode(0),
        pivotX(0.0f),
        pivotY(0.0f),
        display(nullptr),
        globalDirty(false),
        hasDeformVertices(false),
        verticesData(nullptr),
        verticesDirty(false)
    {}
};

struct EventRec
{
    std::string type;
    std::string name;
    float time;
    int stateKind; // -1 none, 0 active, 1 detached
    int stateIndex;
    const ActionData* actionData;
    UserData* data;
    bool hasBone;
    std::string boneName;
    bool hasSlot;
    std::string slotName;

    EventRec() :
        time(0.0f),
        stateKind(-1),
        stateIndex(-1),
        actionData(nullptr),
        data(nullptr),
        hasBone(false),
        hasSlot(false)
    {}
};

inline void copyTransform(Transform& dst, const Transform& src)
{
    dst.x = src.x;
    dst.y = src.y;
    dst.skew = src.skew;
    dst.rotation = src.rotation;
    dst.scaleX = src.scaleX;
    dst.scaleY = src.scaleY;
}

inline void copyMatrix(Matrix& dst, const Matrix& src)
{
    dst.a = src.a;
    dst.b = src.b;
    dst.c = src.c;
    dst.d = src.d;
    dst.tx = src.tx;
    dst.ty = src.ty;
}

inline void copyColor(ColorTransform& dst, const ColorTransform& src)
{
    dst = src;
}

inline bool displayDataIsUnsupported(DisplayData* data)
{
    return data != nullptr && (data->type == DisplayType::Path || data->type == DisplayType::Armature);
}

inline bool displayDataListHasUnsupported(const std::vector<DisplayData*>* datas)
{
    if (datas == nullptr)
    {
        return false;
    }

    for (const auto data : *datas)
    {
        if (displayDataIsUnsupported(data))
        {
            return true;
        }
    }

    return false;
}
} // namespace

struct AnimationCheckpointData
{
    Armature* armature;
    unsigned lifetime;

    float animationTimeScale;
    float inheritTimeScale;
    bool animationDirty;
    int lastStateIndex;

    bool flipX;
    bool flipY;
    bool slotsDirty;
    bool zOrderDirty;

    std::vector<std::string> boneNames;
    std::vector<std::string> slotNames;
    std::vector<BoneRec> bones;
    std::vector<SlotRec> slots;
    std::vector<StateRec> states;
    std::vector<StateRec> detachedStates;
    std::vector<EventRec> events;

    AnimationCheckpointData() :
        armature(nullptr),
        lifetime(0),
        animationTimeScale(1.0f),
        inheritTimeScale(1.0f),
        animationDirty(false),
        lastStateIndex(-1),
        flipX(false),
        flipY(false),
        slotsDirty(false),
        zOrderDirty(false)
    {}
};

class AnimationCheckpointImpl
{
public:
    using Ptr = std::shared_ptr<const AnimationCheckpointData>;

    struct TimelineCapturePair
    {
        TimelineRec rec;
        const TimelineState* pointer;
    };

    static int _kindOfTimeline(TimelineState* timeline)
    {
        const auto typeIndex = timeline->getClassTypeIndex();

        if (typeIndex == ActionTimelineState::getTypeIndex())
        {
            return KindAction;
        }
        if (typeIndex == ZOrderTimelineState::getTypeIndex())
        {
            return KindZOrder;
        }
        if (typeIndex == BoneAllTimelineState::getTypeIndex())
        {
            return KindBoneAll;
        }
        if (typeIndex == BoneTranslateTimelineState::getTypeIndex())
        {
            return KindBoneTranslate;
        }
        if (typeIndex == BoneRotateTimelineState::getTypeIndex())
        {
            return KindBoneRotate;
        }
        if (typeIndex == BoneScaleTimelineState::getTypeIndex())
        {
            return KindBoneScale;
        }
        if (typeIndex == SlotDislayTimelineState::getTypeIndex())
        {
            return KindSlotDisplay;
        }
        if (typeIndex == SlotColorTimelineState::getTypeIndex())
        {
            return KindSlotColor;
        }
        if (typeIndex == DeformTimelineState::getTypeIndex())
        {
            return KindSlotDeform;
        }

        return -1;
    }

    static void _captureBaseTimeline(const TimelineState* timeline, TimelineRec& rec)
    {
        rec.playState = timeline->playState;
        rec.currentPlayTimes = timeline->currentPlayTimes;
        rec.currentTime = timeline->currentTime;

        rec.tweenState = (int)timeline->_tweenState;
        rec.frameRate = timeline->_frameRate;
        rec.frameValueOffset = timeline->_frameValueOffset;
        rec.frameCount = timeline->_frameCount;
        rec.frameOffset = timeline->_frameOffset;
        rec.frameIndex = timeline->_frameIndex;
        rec.frameRateR = timeline->_frameRateR;
        rec.position = timeline->_position;
        rec.duration = timeline->_duration;
        rec.timeScale = timeline->_timeScale;
        rec.timeOffset = timeline->_timeOffset;
        rec.timelineData = timeline->_timelineData;
    }

    static void _captureTweenTimeline(const TweenTimelineState* timeline, TimelineRec& rec)
    {
        rec.tweenType = (int)timeline->_tweenType;
        rec.curveCount = timeline->_curveCount;
        rec.framePosition = timeline->_framePosition;
        rec.frameDurationR = timeline->_frameDurationR;
        rec.tweenProgress = timeline->_tweenProgress;
        rec.tweenEasing = timeline->_tweenEasing;
    }

    static bool _captureTimeline(TimelineState* timeline, int kind, TimelineRec& rec, bool& supported)
    {
        rec = TimelineRec();
        rec.kind = kind;

        switch (kind)
        {
            case KindAction:
            case KindZOrder:
                _captureBaseTimeline(timeline, rec);
                return true;

            case KindBoneAll:
            case KindBoneTranslate:
            case KindBoneRotate:
            case KindBoneScale:
            {
                const auto boneTimeline = static_cast<BoneTimelineState*>(timeline);
                _captureBaseTimeline(timeline, rec);
                _captureTweenTimeline(static_cast<TweenTimelineState*>(timeline), rec);
                rec.owner = boneTimeline->bone->getName();
                return true;
            }

            case KindSlotDisplay:
            {
                const auto slotTimeline = static_cast<SlotTimelineState*>(timeline);
                _captureBaseTimeline(timeline, rec);
                _captureTweenTimeline(static_cast<TweenTimelineState*>(timeline), rec);
                rec.owner = slotTimeline->slot->getName();
                rec.parentOwner = slotTimeline->slot->getParent()->getName();
                return true;
            }

            case KindSlotColor:
            {
                const auto slotTimeline = static_cast<SlotTimelineState*>(timeline);
                const auto colorTimeline = static_cast<SlotColorTimelineState*>(timeline);
                _captureBaseTimeline(timeline, rec);
                _captureTweenTimeline(static_cast<TweenTimelineState*>(timeline), rec);
                rec.owner = slotTimeline->slot->getName();
                rec.parentOwner = slotTimeline->slot->getParent()->getName();
                rec.colorDirty = colorTimeline->_dirty;
                for (int i = 0; i < 8; ++i)
                {
                    rec.colorCurrent[i] = colorTimeline->_current[i];
                    rec.colorDelta[i] = colorTimeline->_delta[i];
                    rec.colorResult[i] = colorTimeline->_result[i];
                }
                return true;
            }

            case KindSlotDeform:
            {
                const auto slotTimeline = static_cast<SlotTimelineState*>(timeline);
                const auto deformTimeline = static_cast<DeformTimelineState*>(timeline);
                _captureBaseTimeline(timeline, rec);
                _captureTweenTimeline(static_cast<TweenTimelineState*>(timeline), rec);
                rec.owner = slotTimeline->slot->getName();
                rec.parentOwner = slotTimeline->slot->getParent()->getName();
                rec.vertexOffset = deformTimeline->vertexOffset;
                rec.deformDirty = deformTimeline->_dirty;
                rec.deformFrameFloatOffset = deformTimeline->_frameFloatOffset;
                rec.deformCount = deformTimeline->_deformCount;
                rec.deformValueCount = deformTimeline->_valueCount;
                rec.deformValueOffset = deformTimeline->_valueOffset;
                rec.deformCurrent = deformTimeline->_current;
                rec.deformDelta = deformTimeline->_delta;
                rec.deformResult = deformTimeline->_result;
                return true;
            }

            default:
                supported = false;
                return false;
        }
    }

    static bool _captureState(AnimationState* state, StateRec& rec, bool detached, bool& supported)
    {
        if (state == nullptr)
        {
            supported = false;
            return false;
        }

        rec = StateRec();
        rec.name = state->name;
        rec.group = state->group;
        rec.actionEnabled = state->actionEnabled;
        rec.additiveBlending = state->additiveBlending;
        rec.displayControl = state->displayControl;
        rec.resetToPose = state->resetToPose;
        rec.playTimes = state->playTimes;
        rec.layer = state->layer;
        rec.timeScale = state->timeScale;
        rec.weight = state->weight;
        rec.autoFadeOutTime = state->autoFadeOutTime;
        rec.fadeTotalTime = state->fadeTotalTime;
        rec.playheadState = state->_playheadState;
        rec.fadeState = state->_fadeState;
        rec.subFadeState = state->_subFadeState;
        rec.position = state->_position;
        rec.duration = state->_duration;
        rec.fadeProgress = state->_fadeProgress;
        rec.weightResult = state->_weightResult;
        rec.fadeTime = state->_fadeTime;
        rec.time = state->_time;
        rec.timelineDirty = state->_timelineDirty;
        rec.boneMask = state->_boneMask;

        if (state->_animationData == nullptr)
        {
            // A state already returned to the pool may still be referenced by
            // pending events. It no longer carries timeline data; rebuild it as
            // a bare state so event->animationState stays a real object.
            if (detached)
            {
                rec.animationData = nullptr;
                rec.animationName.clear();
                rec.hasActionTimeline = false;
                rec.hasZOrderTimeline = false;
                return true;
            }

            supported = false;
            return false;
        }

        rec.animationData = state->_animationData;
        rec.animationName = state->_animationData->name;

        // Reject a Play action that would start a new animation: this cannot be
        // reproduced by a restore that must not execute actions.
        if (state->actionEnabled && state->_animationData->actionTimeline != nullptr)
        {
            const auto actionTimelineData = state->_animationData->actionTimeline;
            const auto dragonBonesData = state->_animationData->parent->parent;
            const auto frameArray = dragonBonesData->frameArray;
            const auto timelineArray = dragonBonesData->timelineArray;
            const auto frameCount = timelineArray[actionTimelineData->offset + (unsigned)BinaryOffset::TimelineKeyFrameCount];
            const auto& actions = state->_animationData->parent->actions;

            for (unsigned i = 0; i < frameCount; ++i)
            {
                const auto frameOffset = state->_animationData->frameOffset +
                    timelineArray[actionTimelineData->offset + (unsigned)BinaryOffset::TimelineFrameOffset + i];
                const unsigned actionCount = frameArray[frameOffset + 1];

                for (unsigned j = 0; j < actionCount; ++j)
                {
                    const auto actionIndex = frameArray[frameOffset + 2 + j];
                    if (actionIndex < actions.size() && actions[actionIndex] != nullptr &&
                        actions[actionIndex]->type == ActionType::Play)
                    {
                        supported = false;
                        return false;
                    }
                }
            }
        }

        if (state->_actionTimeline != nullptr)
        {
            int kind = _kindOfTimeline(state->_actionTimeline);
            if (kind != KindAction)
            {
                supported = false;
                return false;
            }

            rec.hasActionTimeline = true;
            if (!_captureTimeline(state->_actionTimeline, KindAction, rec.actionTimeline, supported))
            {
                return false;
            }
        }

        if (state->_zOrderTimeline != nullptr)
        {
            if (_kindOfTimeline(state->_zOrderTimeline) != KindZOrder)
            {
                supported = false;
                return false;
            }

            rec.hasZOrderTimeline = true;
            if (!_captureTimeline(state->_zOrderTimeline, KindZOrder, rec.zOrderTimeline, supported))
            {
                return false;
            }
        }

        // Bone timelines.
        std::vector<TimelineCapturePair> bonePairs;
        std::vector<TimelineCapturePair> slotPairs;

        for (const auto timeline : state->_boneTimelines)
        {
            const auto kind = _kindOfTimeline(timeline);
            if (kind < KindBoneAll || kind > KindBoneScale)
            {
                supported = false;
                return false;
            }

            TimelineCapturePair pair;
            pair.rec = TimelineRec();
            if (!_captureTimeline(timeline, kind, pair.rec, supported))
            {
                return false;
            }
            pair.pointer = timeline;
            bonePairs.push_back(pair);
        }

        for (const auto timeline : state->_slotTimelines)
        {
            const auto kind = _kindOfTimeline(timeline);
            if (kind < KindSlotDisplay || kind > KindSlotDeform)
            {
                supported = false;
                return false;
            }

            TimelineCapturePair pair;
            pair.rec = TimelineRec();
            if (!_captureTimeline(timeline, kind, pair.rec, supported))
            {
                return false;
            }
            pair.pointer = timeline;
            slotPairs.push_back(pair);
        }

        // Constraints are not supported.
        if (!state->_constraintTimelines.empty())
        {
            supported = false;
            return false;
        }

        // Bone poses.
        for (const auto& pair : state->_bonePoses)
        {
            BonePoseRec poseRec;
            poseRec.name = pair.first;
            if (pair.second != nullptr)
            {
                copyTransform(poseRec.current, pair.second->current);
                copyTransform(poseRec.delta, pair.second->delta);
                copyTransform(poseRec.result, pair.second->result);
            }
            rec.bonePoses.push_back(poseRec);
        }

        // Pose timeline references (order matters, e.g. for slot deform order).
        std::map<const TimelineState*, int> bonePairIndex;
        std::map<const TimelineState*, int> slotPairIndex;
        for (std::size_t i = 0; i < bonePairs.size(); ++i)
        {
            bonePairIndex[bonePairs[i].pointer] = (int)i;
        }
        for (std::size_t i = 0; i < slotPairs.size(); ++i)
        {
            slotPairIndex[slotPairs[i].pointer] = (int)i;
        }

        for (const auto& pair : state->_poseTimelines)
        {
            PoseRef ref;
            if (pair.second == AnimationState::BaseTimelineType::Bone)
            {
                const auto iterator = bonePairIndex.find(pair.first);
                if (iterator == bonePairIndex.end())
                {
                    supported = false;
                    return false;
                }
                ref.ownerKind = PoseBone;
                ref.index = iterator->second;
            }
            else if (pair.second == AnimationState::BaseTimelineType::Slot)
            {
                const auto iterator = slotPairIndex.find(pair.first);
                if (iterator == slotPairIndex.end())
                {
                    supported = false;
                    return false;
                }
                ref.ownerKind = PoseSlot;
                ref.index = iterator->second;
            }
            else
            {
                // Constraint pose timeline: unsupported.
                supported = false;
                return false;
            }

            rec.poseRefs.push_back(ref);
        }

        for (const auto& pair : bonePairs)
        {
            rec.boneTimelines.push_back(pair.rec);
        }
        for (const auto& pair : slotPairs)
        {
            rec.slotTimelines.push_back(pair.rec);
        }

        return true;
    }

    static bool _captureArmature(Armature& armature, AnimationCheckpointData& data)
    {
        if (armature._armatureData == nullptr || armature._animation == nullptr ||
            armature._dragonBones == nullptr || armature._proxy == nullptr)
        {
            return false;
        }

        if (armature._lockUpdate || armature._checkpointBusy != 0 || armature._advanceDepth != 0 ||
            armature._dragonBones->_eventDispatchDepth != 0)
        {
            return false;
        }

        if (!armature._constraints.empty())
        {
            return false;
        }

        // Pending Play actions would run on the next update; unsupported.
        for (const auto action : armature._actions)
        {
            if (action != nullptr && action->actionData != nullptr &&
                action->actionData->type == ActionType::Play)
            {
                return false;
            }
        }

        data.armature = &armature;
        data.lifetime = armature._checkpointLifetime;

        const auto animation = armature._animation;

        data.animationTimeScale = animation->timeScale;
        data.inheritTimeScale = animation->_inheritTimeScale;
        data.animationDirty = animation->_animationDirty;
        data.lastStateIndex = -1;
        data.flipX = armature._flipX;
        data.flipY = armature._flipY;
        data.slotsDirty = armature._slotsDirty;
        data.zOrderDirty = armature._zOrderDirty;

        // Bones.
        data.boneNames.clear();
        data.bones.clear();
        for (const auto bone : armature._bones)
        {
            if (bone == nullptr || bone->getBoneData() == nullptr)
            {
                return false;
            }

            BoneRec boneRec;
            boneRec.name = bone->getName();
            copyTransform(boneRec.animationPose, bone->animationPose);
            copyTransform(boneRec.offset, bone->offset);
            boneRec.offsetMode = (int)bone->offsetMode;
            copyMatrix(boneRec.globalTransformMatrix, bone->globalTransformMatrix);
            copyTransform(boneRec.global, bone->global);
            boneRec.transformDirty = bone->_transformDirty;
            boneRec.childrenTransformDirty = bone->_childrenTransformDirty;
            boneRec.localDirty = bone->_localDirty;
            boneRec.hasConstraint = bone->_hasConstraint;
            boneRec.visible = bone->_visible;
            boneRec.globalDirty = bone->_globalDirty;
            boneRec.blendState = bone->_blendState;

            if (boneRec.hasConstraint)
            {
                return false;
            }

            data.boneNames.push_back(boneRec.name);
            data.bones.push_back(boneRec);
        }

        // Slots.
        data.slotNames.clear();
        data.slots.clear();
        for (const auto slot : armature._slots)
        {
            if (slot == nullptr || slot->getSlotData() == nullptr || slot->getParent() == nullptr)
            {
                return false;
            }

            if (slot->getChildArmature() != nullptr)
            {
                return false;
            }

            if (displayDataIsUnsupported(slot->_displayData) ||
                displayDataListHasUnsupported(slot->getRawDisplayDatas()))
            {
                return false;
            }

            for (const auto& displayPair : slot->_displayList)
            {
                if (displayPair.second == DisplayType::Armature || displayPair.second == DisplayType::Path)
                {
                    return false;
                }
            }

            SlotRec slotRec;
            slotRec.name = slot->getName();
            slotRec.displayController = slot->displayController;
            slotRec.displayIndex = slot->_displayIndex;
            slotRec.animationDisplayIndex = slot->_animationDisplayIndex;
            slotRec.zOrder = slot->_zOrder;
            slotRec.displayDirty = slot->_displayDirty;
            slotRec.zOrderDirty = slot->_zOrderDirty;
            slotRec.visibleDirty = slot->_visibleDirty;
            slotRec.blendModeDirty = slot->_blendModeDirty;
            slotRec.transformDirty = slot->_transformDirty;
            slotRec.colorDirty = slot->_colorDirty;
            slotRec.visible = slot->_visible;
            slotRec.blendMode = (int)slot->_blendMode;
            slotRec.pivotX = slot->_pivotX;
            slotRec.pivotY = slot->_pivotY;
            copyMatrix(slotRec.globalTransformMatrix, slot->globalTransformMatrix);
            copyMatrix(slotRec.localMatrix, slot->_localMatrix);
            copyTransform(slotRec.global, slot->global);
            copyTransform(slotRec.offset, slot->offset);
            slotRec.globalDirty = slot->_globalDirty;
            copyColor(slotRec.colorTransform, slot->_colorTransform);
            slotRec.display = slot->_display;
            slotRec.displayList = slot->_displayList;

            if (slot->_deformVertices != nullptr)
            {
                slotRec.hasDeformVertices = true;
                slotRec.verticesData = slot->_deformVertices->verticesData;
                slotRec.verticesDirty = slot->_deformVertices->verticesDirty;
                slotRec.vertices = slot->_deformVertices->vertices;
                slotRec.deformBoneNames.clear();
                for (const auto bone : slot->_deformVertices->bones)
                {
                    slotRec.deformBoneNames.push_back(bone != nullptr ? bone->getName() : std::string());
                }
            }

            data.slotNames.push_back(slotRec.name);
            data.slots.push_back(slotRec);
        }

        // Animation states.
        data.states.clear();
        std::map<const AnimationState*, int> activeIndex;
        for (std::size_t i = 0; i < animation->_animationStates.size(); ++i)
        {
            const auto state = animation->_animationStates[i];
            StateRec rec;
            bool supported = true;
            if (!_captureState(state, rec, false, supported))
            {
                return false;
            }
            activeIndex[state] = (int)i;
            data.states.push_back(rec);
        }

        if (animation->_lastAnimationState != nullptr)
        {
            const auto iterator = activeIndex.find(animation->_lastAnimationState);
            data.lastStateIndex = iterator != activeIndex.end() ? iterator->second : -1;
        }

        // Pending events that belong to this armature.
        data.events.clear();
        std::map<const AnimationState*, int> detachedIndex;
        for (const auto event : armature._dragonBones->_events)
        {
            if (event == nullptr || event->armature != &armature)
            {
                continue;
            }

            EventRec eventRec;
            eventRec.type = event->type;
            eventRec.name = event->name;
            eventRec.time = event->time;
            eventRec.actionData = event->actionData;
            eventRec.data = event->data;

            if (event->bone != nullptr)
            {
                eventRec.hasBone = true;
                eventRec.boneName = event->bone->getName();
            }

            if (event->slot != nullptr)
            {
                eventRec.hasSlot = true;
                eventRec.slotName = event->slot->getName();
            }

            if (event->animationState != nullptr &&
                event->animationState->_armature != nullptr &&
                event->animationState->_armature != &armature)
            {
                // A state that now belongs to another armature must not leak
                // into this checkpoint.
                eventRec.stateKind = -1;
                eventRec.stateIndex = -1;
            }
            else if (event->animationState != nullptr)
            {
                const auto activeIterator = activeIndex.find(event->animationState);
                if (activeIterator != activeIndex.end())
                {
                    eventRec.stateKind = 0;
                    eventRec.stateIndex = activeIterator->second;
                }
                else
                {
                    const auto detachedIterator = detachedIndex.find(event->animationState);
                    if (detachedIterator != detachedIndex.end())
                    {
                        eventRec.stateKind = 1;
                        eventRec.stateIndex = detachedIterator->second;
                    }
                    else
                    {
                        StateRec detachedRec;
                        bool supported = true;
                        if (!_captureState(event->animationState, detachedRec, true, supported) || !supported)
                        {
                            return false;
                        }

                        const int detachedSlot = (int)data.detachedStates.size();
                        detachedIndex[event->animationState] = detachedSlot;
                        data.detachedStates.push_back(detachedRec);
                        eventRec.stateKind = 1;
                        eventRec.stateIndex = detachedSlot;
                    }
                }
            }

            data.events.push_back(eventRec);
        }

        return true;
    }

    // ---------------------------------------------------------------------
    // Restore
    // ---------------------------------------------------------------------

    static bool _validateTimelineForRestore(const TimelineRec& rec, Armature& armature)
    {
        switch (rec.kind)
        {
            case KindAction:
            case KindZOrder:
                return true;

            case KindBoneAll:
            case KindBoneTranslate:
            case KindBoneRotate:
            case KindBoneScale:
                return armature.getBone(rec.owner) != nullptr;

            case KindSlotDisplay:
            case KindSlotColor:
            case KindSlotDeform:
            {
                const auto slot = armature.getSlot(rec.owner);
                return slot != nullptr && slot->getParent() != nullptr &&
                    slot->getParent()->getName() == rec.parentOwner;
            }

            default:
                return false;
        }
    }

    static bool _validateStateForRestore(
        const StateRec& rec, Armature& armature, const std::map<std::string, AnimationData*>& animations
    )
    {
        if (rec.animationData != nullptr)
        {
            const auto iterator = animations.find(rec.animationName);
            if (iterator == animations.end() || iterator->second != rec.animationData)
            {
                return false;
            }

            if (rec.hasActionTimeline && !_validateTimelineForRestore(rec.actionTimeline, armature))
            {
                return false;
            }
            if (rec.hasZOrderTimeline && !_validateTimelineForRestore(rec.zOrderTimeline, armature))
            {
                return false;
            }

            for (const auto& timelineRec : rec.boneTimelines)
            {
                if (!_validateTimelineForRestore(timelineRec, armature))
                {
                    return false;
                }
            }
            for (const auto& timelineRec : rec.slotTimelines)
            {
                if (!_validateTimelineForRestore(timelineRec, armature))
                {
                    return false;
                }
            }

            for (const auto& poseRec : rec.bonePoses)
            {
                if (armature.getBone(poseRec.name) == nullptr)
                {
                    return false;
                }
            }
        }
        else
        {
            if (rec.hasActionTimeline || rec.hasZOrderTimeline ||
                !rec.boneTimelines.empty() || !rec.slotTimelines.empty())
            {
                return false;
            }
        }

        for (const auto& poseRef : rec.poseRefs)
        {
            if (poseRef.ownerKind == PoseBone)
            {
                if (poseRef.index < 0 || (std::size_t)poseRef.index >= rec.boneTimelines.size())
                {
                    return false;
                }
            }
            else if (poseRef.ownerKind == PoseSlot)
            {
                if (poseRef.index < 0 || (std::size_t)poseRef.index >= rec.slotTimelines.size())
                {
                    return false;
                }
            }
            else
            {
                return false;
            }
        }

        return true;
    }

    static void _copyBaseTimelineToRuntime(TimelineState* timeline, const TimelineRec& rec)
    {
        timeline->playState = rec.playState;
        timeline->currentPlayTimes = rec.currentPlayTimes;
        timeline->currentTime = rec.currentTime;

        timeline->_tweenState = (TimelineState::TweenState)rec.tweenState;
        timeline->_frameRate = rec.frameRate;
        timeline->_frameValueOffset = rec.frameValueOffset;
        timeline->_frameCount = rec.frameCount;
        timeline->_frameOffset = rec.frameOffset;
        timeline->_frameIndex = rec.frameIndex;
        timeline->_frameRateR = rec.frameRateR;
        timeline->_position = rec.position;
        timeline->_duration = rec.duration;
        timeline->_timeScale = rec.timeScale;
        timeline->_timeOffset = rec.timeOffset;
    }

    static void _copyTweenTimelineToRuntime(TweenTimelineState* timeline, const TimelineRec& rec)
    {
        timeline->_tweenType = (TweenType)rec.tweenType;
        timeline->_curveCount = rec.curveCount;
        timeline->_framePosition = rec.framePosition;
        timeline->_frameDurationR = rec.frameDurationR;
        timeline->_tweenProgress = rec.tweenProgress;
        timeline->_tweenEasing = rec.tweenEasing;
    }

    static TimelineState* _buildTimeline(
        const TimelineRec& rec, Armature* armature, AnimationState* state,
        std::map<std::string, BonePose*>& bonePoses, bool& supported
    )
    {
        TimelineData* timelineData = rec.timelineData;

        switch (rec.kind)
        {
            case KindBoneAll:
            case KindBoneTranslate:
            case KindBoneRotate:
            case KindBoneScale:
            {
                BoneTimelineState* timeline = nullptr;
                if (rec.kind == KindBoneAll)
                {
                    timeline = BaseObject::borrowObject<BoneAllTimelineState>();
                }
                else if (rec.kind == KindBoneTranslate)
                {
                    timeline = BaseObject::borrowObject<BoneTranslateTimelineState>();
                }
                else if (rec.kind == KindBoneRotate)
                {
                    timeline = BaseObject::borrowObject<BoneRotateTimelineState>();
                }
                else
                {
                    timeline = BaseObject::borrowObject<BoneScaleTimelineState>();
                }

                auto bone = armature->getBone(rec.owner);
                if (bone == nullptr)
                {
                    supported = false;
                    return nullptr;
                }

                auto poseIterator = bonePoses.find(rec.owner);
                if (poseIterator == bonePoses.end())
                {
                    auto pose = BaseObject::borrowObject<BonePose>();
                    state->_bonePoses[rec.owner] = pose;
                    bonePoses[rec.owner] = pose;
                    poseIterator = bonePoses.find(rec.owner);
                }

                timeline->bone = bone;
                timeline->bonePose = poseIterator->second;
                timeline->init(armature, state, timelineData);
                _copyBaseTimelineToRuntime(timeline, rec);
                _copyTweenTimelineToRuntime(static_cast<TweenTimelineState*>(timeline), rec);
                return timeline;
            }

            case KindSlotDisplay:
            {
                auto timeline = BaseObject::borrowObject<SlotDislayTimelineState>();
                auto slot = armature->getSlot(rec.owner);
                if (slot == nullptr)
                {
                    supported = false;
                    return nullptr;
                }

                timeline->slot = slot;
                timeline->init(armature, state, timelineData);
                _copyBaseTimelineToRuntime(timeline, rec);
                _copyTweenTimelineToRuntime(static_cast<TweenTimelineState*>(timeline), rec);
                return timeline;
            }

            case KindSlotColor:
            {
                auto timeline = BaseObject::borrowObject<SlotColorTimelineState>();
                auto slot = armature->getSlot(rec.owner);
                if (slot == nullptr)
                {
                    supported = false;
                    return nullptr;
                }

                timeline->slot = slot;
                timeline->init(armature, state, timelineData);
                _copyBaseTimelineToRuntime(timeline, rec);
                _copyTweenTimelineToRuntime(static_cast<TweenTimelineState*>(timeline), rec);
                timeline->_dirty = rec.colorDirty;
                for (int i = 0; i < 8; ++i)
                {
                    timeline->_current[i] = rec.colorCurrent[i];
                    timeline->_delta[i] = rec.colorDelta[i];
                    timeline->_result[i] = rec.colorResult[i];
                }
                return timeline;
            }

            case KindSlotDeform:
            {
                auto timeline = BaseObject::borrowObject<DeformTimelineState>();
                auto slot = armature->getSlot(rec.owner);
                if (slot == nullptr)
                {
                    supported = false;
                    return nullptr;
                }

                timeline->slot = slot;
                if (timelineData == nullptr)
                {
                    timeline->vertexOffset = rec.vertexOffset;
                }

                timeline->init(armature, state, timelineData);

                if (timelineData != nullptr && timeline->vertexOffset != rec.vertexOffset)
                {
                    supported = false;
                    return nullptr;
                }

                _copyBaseTimelineToRuntime(timeline, rec);
                _copyTweenTimelineToRuntime(static_cast<TweenTimelineState*>(timeline), rec);
                timeline->_dirty = rec.deformDirty;
                timeline->_frameFloatOffset = rec.deformFrameFloatOffset;
                timeline->_deformCount = rec.deformCount;
                timeline->_valueCount = rec.deformValueCount;
                timeline->_valueOffset = rec.deformValueOffset;
                timeline->_current = rec.deformCurrent;
                timeline->_delta = rec.deformDelta;
                timeline->_result = rec.deformResult;
                return timeline;
            }

            default:
                supported = false;
                return nullptr;
        }
    }

    static AnimationState* _buildState(
        const StateRec& rec, Armature* armature, AnimationData* animationData,
        bool& supported
    )
    {
        animationData = animationData != nullptr ? animationData : rec.animationData;

        auto state = BaseObject::borrowObject<AnimationState>();
        state->_armature = armature;
        state->_animationData = animationData;

        state->name = rec.name;
        state->group = rec.group;
        state->actionEnabled = rec.actionEnabled;
        state->additiveBlending = rec.additiveBlending;
        state->displayControl = rec.displayControl;
        state->resetToPose = rec.resetToPose;
        state->playTimes = rec.playTimes;
        state->layer = rec.layer;
        state->timeScale = rec.timeScale;
        state->weight = rec.weight;
        state->autoFadeOutTime = rec.autoFadeOutTime;
        state->fadeTotalTime = rec.fadeTotalTime;

        state->_playheadState = rec.playheadState;
        state->_fadeState = rec.fadeState;
        state->_subFadeState = rec.subFadeState;
        state->_position = rec.position;
        state->_duration = rec.duration;
        state->_fadeProgress = rec.fadeProgress;
        state->_weightResult = rec.weightResult;
        state->_fadeTime = rec.fadeTime;
        state->_time = rec.time;
        state->_timelineDirty = rec.timelineDirty;
        state->_boneMask = rec.boneMask;
        state->_checkpointIgnoreCache = true;

        if (animationData == nullptr)
        {
            // Bare detached state used only as an event target. Give it a
            // self-contained action timeline so pointer users (getCurrentTime,
            // isPlaying) stay safe even though it is not in the active list.
            auto timeline = BaseObject::borrowObject<ActionTimelineState>();
            timeline->_armature = armature;
            timeline->_animationState = state;
            timeline->_position = 0.0f;
            timeline->_duration = rec.duration > 0.0f ? rec.duration : 1.0f;
            timeline->_timeScale = 1.0f;
            timeline->_timeOffset = 0.0f;
            timeline->_frameRate = 1;
            timeline->_frameRateR = 1.0f;
            timeline->_frameCount = 0;
            timeline->playState = 1;
            timeline->currentPlayTimes = 1;
            timeline->currentTime = 0.0f;
            state->_actionTimeline = timeline;
            return state;
        }

        // Timelines are only rebuilt when their owners exist. The capture-side
        // pose bookkeeping can still be missing a bone pose for a state whose
        // timelines were already pooled; validate owners up front so partial
        // construction is never attempted.
        for (const auto& timelineRec : rec.boneTimelines)
        {
            if (armature->getBone(timelineRec.owner) == nullptr)
            {
                supported = false;
                return state;
            }
        }
        for (const auto& timelineRec : rec.slotTimelines)
        {
            if (armature->getSlot(timelineRec.owner) == nullptr)
            {
                supported = false;
                return state;
            }
        }

        // Bone poses first, so timelines can bind to them.
        std::map<std::string, BonePose*> bonePoses;
        for (const auto& poseRec : rec.bonePoses)
        {
            auto pose = BaseObject::borrowObject<BonePose>();
            copyTransform(pose->current, poseRec.current);
            copyTransform(pose->delta, poseRec.delta);
            copyTransform(pose->result, poseRec.result);
            state->_bonePoses[poseRec.name] = pose;
            bonePoses[poseRec.name] = pose;
        }

        // Action timeline has to exist before the others bind to it.
        if (rec.hasActionTimeline)
        {
            // The action timeline exists even for animations without action
            // frames (its timeline data is null then); AnimationState updates
            // it unconditionally.
            auto timeline = BaseObject::borrowObject<ActionTimelineState>();
            timeline->init(armature, state, rec.actionTimeline.timelineData);
            _copyBaseTimelineToRuntime(timeline, rec.actionTimeline);
            state->_actionTimeline = timeline;
        }

        if (rec.hasZOrderTimeline)
        {
            auto timeline = BaseObject::borrowObject<ZOrderTimelineState>();
            timeline->init(armature, state, rec.zOrderTimeline.timelineData);
            _copyBaseTimelineToRuntime(timeline, rec.zOrderTimeline);
            state->_zOrderTimeline = timeline;
        }

        for (const auto& timelineRec : rec.boneTimelines)
        {
            auto timeline = _buildTimeline(timelineRec, armature, state, bonePoses, supported);
            if (timeline == nullptr)
            {
                return state;
            }
            state->_boneTimelines.push_back(static_cast<BoneTimelineState*>(timeline));
        }

        for (const auto& timelineRec : rec.slotTimelines)
        {
            auto timeline = _buildTimeline(timelineRec, armature, state, bonePoses, supported);
            if (timeline == nullptr)
            {
                return state;
            }
            state->_slotTimelines.push_back(static_cast<SlotTimelineState*>(timeline));
        }

        for (const auto& poseRef : rec.poseRefs)
        {
            if (poseRef.ownerKind == PoseBone)
            {
                state->_poseTimelines.push_back(std::make_pair(
                    state->_boneTimelines[(std::size_t)poseRef.index],
                    AnimationState::BaseTimelineType::Bone
                ));
            }
            else
            {
                state->_poseTimelines.push_back(std::make_pair(
                    state->_slotTimelines[(std::size_t)poseRef.index],
                    AnimationState::BaseTimelineType::Slot
                ));
            }
        }

        return state;
    }

    static void _restoreBone(Bone* bone, const BoneRec& rec)
    {
        copyTransform(bone->animationPose, rec.animationPose);
        copyTransform(bone->offset, rec.offset);
        bone->offsetMode = (OffsetMode)rec.offsetMode;
        copyMatrix(bone->globalTransformMatrix, rec.globalTransformMatrix);
        copyTransform(bone->global, rec.global);
        bone->_transformDirty = rec.transformDirty;
        bone->_childrenTransformDirty = rec.childrenTransformDirty;
        bone->_localDirty = rec.localDirty;
        bone->_hasConstraint = rec.hasConstraint;
        bone->_visible = rec.visible;
        bone->_globalDirty = rec.globalDirty;
        bone->_blendState = rec.blendState;

        // Detach from shared cached-frame storage; the restored instance
        // recomputes its transforms and never reads or writes shared frames.
        bone->_cachedFrameIndex = -1;
        bone->_cachedFrameIndices = nullptr;
    }

    static void _restoreSlot(Slot* slot, const SlotRec& rec, Armature* armature)
    {
        slot->displayController = rec.displayController;
        slot->_displayIndex = rec.displayIndex;
        slot->_animationDisplayIndex = rec.animationDisplayIndex;

        // Re-derive display data (origin, texture, bounding box) for the
        // restored display selection without rolling the display object.
        slot->_updateDisplayData();

        // Restore the captured dirty flags after _updateDisplayData, which may
        // have set them for the new selection.
        slot->_displayDirty = rec.displayDirty;
        slot->_zOrder = rec.zOrder;
        slot->_zOrderDirty = rec.zOrderDirty;
        slot->_visibleDirty = rec.visibleDirty;
        slot->_blendModeDirty = rec.blendModeDirty;
        slot->_transformDirty = rec.transformDirty;
        slot->_colorDirty = rec.colorDirty;
        slot->_visible = rec.visible;
        slot->_blendMode = (BlendMode)rec.blendMode;
        slot->_pivotX = rec.pivotX;
        slot->_pivotY = rec.pivotY;
        copyMatrix(slot->globalTransformMatrix, rec.globalTransformMatrix);
        copyMatrix(slot->_localMatrix, rec.localMatrix);
        copyTransform(slot->global, rec.global);
        copyTransform(slot->offset, rec.offset);
        slot->_globalDirty = rec.globalDirty;
        copyColor(slot->_colorTransform, rec.colorTransform);
        slot->_display = rec.display;
        slot->_childArmature = nullptr;

        slot->_cachedFrameIndex = -1;
        slot->_cachedFrameIndices = nullptr;

        if (rec.hasDeformVertices)
        {
            if (slot->_deformVertices == nullptr)
            {
                slot->_deformVertices = BaseObject::borrowObject<DeformVertices>();
            }

            if (slot->_deformVertices->verticesData != rec.verticesData)
            {
                slot->_deformVertices->init(rec.verticesData, armature);
            }

            slot->_deformVertices->verticesData = rec.verticesData;
            slot->_deformVertices->vertices = rec.vertices;
            slot->_deformVertices->bones.clear();
            for (const auto& boneName : rec.deformBoneNames)
            {
                const auto bone = armature->getBone(boneName);
                if (bone != nullptr)
                {
                    slot->_deformVertices->bones.push_back(bone);
                }
            }
            slot->_deformVertices->verticesDirty = rec.verticesDirty;
        }
        else if (slot->_deformVertices != nullptr)
        {
            slot->_deformVertices->init(nullptr, armature);
        }
    }

    static bool _restore(
        const AnimationCheckpointData& data, Armature& armature
    )
    {
        if (data.armature != &armature ||
            armature._armatureData == nullptr ||
            armature._animation == nullptr ||
            armature._dragonBones == nullptr ||
            armature._proxy == nullptr ||
            armature._checkpointLifetime != data.lifetime ||
            armature._lockUpdate ||
            armature._checkpointBusy != 0 ||
            armature._advanceDepth != 0 ||
            armature._dragonBones->_eventDispatchDepth != 0)
        {
            return false;
        }

        if (!armature._constraints.empty())
        {
            return false;
        }

        // Structure must be unchanged: same bones and same slots set, same
        // names. Slot ORDER is not compared because zOrder may have reordered
        // the live vector since the snapshot; the captured order is restored.
        if (armature._bones.size() != data.boneNames.size() ||
            armature._slots.size() != data.slotNames.size())
        {
            return false;
        }

        for (const auto& boneName : data.boneNames)
        {
            if (armature.getBone(boneName) == nullptr)
            {
                return false;
            }
        }

        for (std::size_t i = 0; i < data.slotNames.size(); ++i)
        {
            const auto slot = armature.getSlot(data.slotNames[i]);
            if (slot == nullptr)
            {
                return false;
            }

            for (const auto& displayPair : slot->_displayList)
            {
                if (displayPair.second == DisplayType::Armature || displayPair.second == DisplayType::Path)
                {
                    return false;
                }
            }

            // The caller-owned external display list must keep the same
            // structure: same length, same entries in the same slots.
            const auto& capturedDisplays = data.slots[i].displayList;
            if (capturedDisplays.size() != slot->_displayList.size())
            {
                return false;
            }
            for (std::size_t j = 0; j < capturedDisplays.size(); ++j)
            {
                if (capturedDisplays[j].second != slot->_displayList[j].second ||
                    capturedDisplays[j].first != slot->_displayList[j].first)
                {
                    return false;
                }
            }

            if (slot->getParent() == nullptr)
            {
                return false;
            }
        }


        // Every captured state's animation data must still be the instance the
        // armature plays, with the same identity.
        const auto animation = armature._animation;
        std::map<std::string, AnimationData*> animations;
        for (const auto& pair : animation->_animations)
        {
            animations[pair.first] = pair.second;
        }

        for (const auto& stateRec : data.states)
        {
            if (!_validateStateForRestore(stateRec, armature, animations))
            {
                return false;
            }
        }

        for (const auto& stateRec : data.detachedStates)
        {
            if (!_validateStateForRestore(stateRec, armature, animations))
            {
                return false;
            }
        }

        // Event references must resolve.
        for (const auto& eventRec : data.events)
        {
            if (eventRec.stateKind == 0 &&
                (eventRec.stateIndex < 0 || (std::size_t)eventRec.stateIndex >= data.states.size()))
            {
                return false;
            }
            if (eventRec.stateKind == 1 &&
                (eventRec.stateIndex < 0 || (std::size_t)eventRec.stateIndex >= data.detachedStates.size()))
            {
                return false;
            }
            if (eventRec.stateKind != -1 && eventRec.stateKind != 0 && eventRec.stateKind != 1)
            {
                return false;
            }
            if (eventRec.hasBone && armature.getBone(eventRec.boneName) == nullptr)
            {
                return false;
            }
            if (eventRec.hasSlot && armature.getSlot(eventRec.slotName) == nullptr)
            {
                return false;
            }
        }

        // ---------- Build everything first, so a failure changes nothing. ----------

        // Resolve slots in the captured order (a permutation of the same
        // instances; zOrder may have reordered them since the snapshot).
        std::vector<Slot*> restoredSlots;
        restoredSlots.reserve(data.slotNames.size());
        for (const auto& slotName : data.slotNames)
        {
            auto slot = armature.getSlot(slotName);
            if (slot == nullptr)
            {
                return false;
            }
            restoredSlots.push_back(slot);
        }


        // Build the replacement animation states in captured order.
        std::vector<AnimationState*> restoredStates;
        restoredStates.reserve(data.states.size());
        for (const auto& stateRec : data.states)
        {
            bool supported = true;
            auto state = _buildState(stateRec, &armature, stateRec.animationData, supported);
            if (!supported || state == nullptr)
            {
                if (state != nullptr)
                {
                    state->returnToPool();
                }
                for (const auto restored : restoredStates)
                {
                    restored->returnToPool();
                }
                return false;
            }
            restoredStates.push_back(state);
        }

        // Detached states exist only as event targets.
        std::vector<AnimationState*> restoredDetached;
        restoredDetached.reserve(data.detachedStates.size());
        for (const auto& stateRec : data.detachedStates)
        {
            bool supported = true;
            auto state = _buildState(stateRec, &armature, nullptr, supported);
            if (!supported || state == nullptr)
            {
                if (state != nullptr)
                {
                    state->returnToPool();
                }
                for (const auto restored : restoredStates)
                {
                    restored->returnToPool();
                }
                for (const auto restored : restoredDetached)
                {
                    restored->returnToPool();
                }
                return false;
            }
            restoredDetached.push_back(state);
        }

        // Clone pending events now.
        std::vector<EventObject*> clonedEvents;
        clonedEvents.reserve(data.events.size());
        for (const auto& eventRec : data.events)
        {
            auto event = BaseObject::borrowObject<EventObject>();
            event->type = eventRec.type;
            event->name = eventRec.name;
            event->time = eventRec.time;
            event->actionData = eventRec.actionData;
            event->data = eventRec.data;
            event->armature = &armature;
            event->bone = eventRec.hasBone ? armature.getBone(eventRec.boneName) : nullptr;
            event->slot = eventRec.hasSlot ? armature.getSlot(eventRec.slotName) : nullptr;

            if (eventRec.stateKind == 0)
            {
                event->animationState = restoredStates[(std::size_t)eventRec.stateIndex];
            }
            else if (eventRec.stateKind == 1)
            {
                event->animationState = restoredDetached[(std::size_t)eventRec.stateIndex];
            }
            else
            {
                event->animationState = nullptr;
            }

            clonedEvents.push_back(event);
        }

        // ---------- Commit. Nothing below can fail. ----------

        armature._checkpointBusy = 1;

        // Return the currently active states and detached event states to the
        // pool. They may have been reset or replaced since the snapshot.
        for (const auto state : animation->_animationStates)
        {
            if (state != nullptr)
            {
                state->returnToPool();
            }
        }
        animation->_animationStates.clear();
        animation->_lastAnimationState = nullptr;

        for (const auto state : armature._checkpointDetachedStates)
        {
            if (state != nullptr)
            {
                state->returnToPool();
            }
        }
        armature._checkpointDetachedStates.clear();

        // Drop this armature's current pending Play actions.
        for (const auto action : armature._actions)
        {
            if (action != nullptr)
            {
                action->returnToPool();
            }
        }
        armature._actions.clear();

        // Remove this armature's current pending events; remember where its
        // oldest pending event sat so unrelated armatures keep relative order.
        std::size_t eventInsertIndex = armature._dragonBones->_events.size();
        {
            auto& events = armature._dragonBones->_events;
            std::size_t writeIndex = 0;
            for (std::size_t readIndex = 0; readIndex < events.size(); ++readIndex)
            {
                const auto event = events[readIndex];
                if (event != nullptr && event->armature == &armature)
                {
                    if (eventInsertIndex == events.size())
                    {
                        eventInsertIndex = writeIndex;
                    }

                    armature._dragonBones->bufferObject(event);
                }
                else
                {
                    events[writeIndex++] = event;
                }
            }

            events.resize(writeIndex);
            if (eventInsertIndex > events.size())
            {
                eventInsertIndex = events.size();
            }
        }

        // Armature-level state.
        armature._flipX = data.flipX;
        armature._flipY = data.flipY;
        armature._slotsDirty = data.slotsDirty;
        armature._zOrderDirty = data.zOrderDirty;
        // A restored instance is uncached; no stale shared index may gate it.
        armature._cacheFrameIndex = -1;

        armature._slots = restoredSlots;
        for (std::size_t i = 0; i < data.slots.size(); ++i)
        {
            _restoreSlot(restoredSlots[i], data.slots[i], &armature);
        }

        for (std::size_t i = 0; i < data.bones.size(); ++i)
        {
            _restoreBone(armature.getBone(data.bones[i].name), data.bones[i]);
        }

        animation->_animationStates = restoredStates;
        animation->_lastAnimationState = data.lastStateIndex >= 0 ?
            restoredStates[(std::size_t)data.lastStateIndex] : nullptr;
        animation->timeScale = data.animationTimeScale;
        animation->_inheritTimeScale = data.inheritTimeScale;
        // The restored instance evaluates uncached; never rebind shared cache.
        animation->_animationDirty = false;

        armature._checkpointDetachedStates = restoredDetached;

        auto& dragonBonesEvents = armature._dragonBones->_events;
        dragonBonesEvents.insert(
            dragonBonesEvents.begin() + (std::ptrdiff_t)eventInsertIndex,
            clonedEvents.begin(),
            clonedEvents.end()
        );

        armature._checkpointUncached = true;
        armature._checkpointBusy = 0;
        return true;
    }
};

// -------------------------------------------------------------------------
// Capture entry point
// -------------------------------------------------------------------------

std::shared_ptr<const AnimationCheckpoint> AnimationCheckpoint::capture(Armature& armature)
{
    auto data = std::make_shared<AnimationCheckpointData>();
    if (!AnimationCheckpointImpl::_captureArmature(armature, *data))
    {
        return nullptr;
    }

    auto checkpoint = std::shared_ptr<AnimationCheckpoint>(new AnimationCheckpoint());
    checkpoint->_data = data;
    return checkpoint;
}

bool AnimationCheckpoint::restore(Armature& armature) const
{
    if (_data == nullptr)
    {
        return false;
    }

    return AnimationCheckpointImpl::_restore(*_data, armature);
}

AnimationCheckpoint::AnimationCheckpoint()
{
}

AnimationCheckpoint::~AnimationCheckpoint()
{
}

DRAGONBONES_NAMESPACE_END
