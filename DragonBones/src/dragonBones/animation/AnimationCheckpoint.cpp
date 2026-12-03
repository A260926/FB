#include "AnimationCheckpoint.h"

#include "Animation.h"
#include "AnimationState.h"
#include "BaseTimelineState.h"
#include "TimelineState.h"
#include "../armature/Armature.h"
#include "../armature/Bone.h"
#include "../armature/Slot.h"
#include "../armature/DeformVertices.h"
#include "../core/DragonBones.h"
#include "../event/EventObject.h"
#include "../model/ArmatureData.h"
#include "../model/AnimationData.h"
#include "../model/DisplayData.h"

DRAGONBONES_NAMESPACE_BEGIN

struct AnimationCheckpoint::BoneSnapshot
{
    std::string name;
    OffsetMode offsetMode;
    Transform offset;
    Transform animationPose;
    Transform global;
    Matrix globalTransformMatrix;
    bool visible;
};

struct AnimationCheckpoint::SlotSnapshot
{
    std::string name;
    Transform offset;
    Transform global;
    Matrix globalTransformMatrix;
    std::string displayController;
    ColorTransform color;
    int displayIndex;
    int animationDisplayIndex;
    int zOrder;
    bool visible;
    BlendMode blendMode;
    bool hasDeform;
    const VerticesData* verticesData;
    std::vector<float> deform;
};

struct AnimationCheckpoint::StateSnapshot
{
    std::string name;
    std::string group;
    std::string animationName;
    unsigned layer;
    unsigned playTimes;
    float timeScale;
    float weight;
    float autoFadeOutTime;
    float fadeTotalTime;
    bool actionEnabled;
    bool additiveBlending;
    bool displayControl;
    bool resetToPose;
    int playheadState;
    int fadeState;
    int subFadeState;
    float position;
    float duration;
    float fadeTime;
    float time;
    float fadeProgress;
    float weightResult;
    bool hasZOrderTimeline;
    int actionPlayState;
    int actionPlayTimes;
    float actionTime;
    int actionFrameIndex;
    int zOrderPlayState;
    int zOrderPlayTimes;
    float zOrderTime;
    int zOrderFrameIndex;
    std::vector<std::string> boneMask;
};

struct AnimationCheckpoint::EventSnapshot
{
    std::string type;
    std::string name;
    std::string stateName;
    std::string boneName;
    std::string slotName;
    float time;
    const ActionData* actionData;
    UserData* data;
};

AnimationCheckpoint::AnimationCheckpoint(Token) :
    _armature(nullptr),
    _armatureData(nullptr),
    _armatureHash(0),
    _generation(0),
    _flipX(false),
    _flipY(false),
    _slotsDirty(false),
    _zOrderDirty(false),
    _animationTimeScale(1.0f)
{
}

// Out-of-line so the private snapshot structs are complete where the vectors
// (and therefore the destructor) are instantiated.
AnimationCheckpoint::~AnimationCheckpoint() = default;

bool AnimationCheckpoint::_isReentrant(const Armature& armature)
{
    if (armature._checkpointUpdating)
    {
        return true;
    }

    if (armature._dragonBones != nullptr && armature._dragonBones->_isAdvancing)
    {
        return true;
    }

    return false;
}

bool AnimationCheckpoint::_isSupported(const Armature& armature) const
{
    const auto armatureData = armature._armatureData;
    if (armatureData == nullptr)
    {
        return false;
    }

    // Constraints (IK) are out of scope.
    if (!armature._constraints.empty())
    {
        return false;
    }

    // Child armatures and path displays are out of scope. Check both the parsed
    // display data and any display list installed at runtime.
    for (const auto slot : armature.getSlots())
    {
        if (slot->getChildArmature() != nullptr)
        {
            return false;
        }

        const auto rawDisplayDatas = slot->getRawDisplayDatas();
        if (rawDisplayDatas != nullptr)
        {
            for (const auto displayData : *rawDisplayDatas)
            {
                if (displayData != nullptr && displayData->type == DisplayType::Path)
                {
                    return false;
                }
            }
        }

        for (const auto& display : slot->getDisplayList())
        {
            if (display.second == DisplayType::Armature || display.second == DisplayType::Path)
            {
                return false;
            }
        }
    }

    // Any Play action (frame actions or armature default actions) would start a
    // new animation and is therefore unsupported.
    for (const auto action : armatureData->actions)
    {
        if (action->type == ActionType::Play)
        {
            return false;
        }
    }

    for (const auto action : armatureData->defaultActions)
    {
        if (action->type == ActionType::Play)
        {
            return false;
        }
    }

    // Constraint timelines are out of scope.
    for (const auto& pair : armatureData->animations)
    {
        if (!pair.second->constraintTimelines.empty())
        {
            return false;
        }
    }

    return true;
}

bool AnimationCheckpoint::_validate(const Armature& armature) const
{
    if (_armature != &armature || armature.hashCode != _armatureHash)
    {
        return false;
    }

    if (armature._armatureData != _armatureData)
    {
        return false;
    }

    if (armature._checkpointGeneration != _generation)
    {
        return false;
    }

    if (!_isSupported(armature))
    {
        return false;
    }

    // Structural identity: same bones and slots, by name. Slot order may differ at
    // this point because a zOrder timeline sorts the slot vector; the exact order
    // itself is restored separately, so compare membership rather than position.
    const auto& bones = armature.getBones();
    const auto& slots = armature.getSlots();
    if (bones.size() != _bones.size() || slots.size() != _slots.size())
    {
        return false;
    }

    for (std::size_t i = 0; i < bones.size(); ++i)
    {
        if (bones[i]->getName() != _bones[i].name)
        {
            return false;
        }
    }

    for (const auto& slotSnap : _slots)
    {
        if (armature.getSlot(slotSnap.name) == nullptr)
        {
            return false;
        }
    }

    // Every captured state must still resolve to existing animation data.
    const auto animation = armature.getAnimation();
    for (const auto& stateSnap : _states)
    {
        if (animation->getAnimations().find(stateSnap.animationName) == animation->getAnimations().end())
        {
            return false;
        }
    }

    return true;
}

std::shared_ptr<const AnimationCheckpoint> AnimationCheckpoint::capture(Armature& armature)
{
    static bool busy = false;
    if (busy || _isReentrant(armature))
    {
        return nullptr;
    }

    auto checkpoint = std::make_shared<AnimationCheckpoint>(Token{});
    busy = true;
    const auto ok = checkpoint->_capture(armature);
    busy = false;

    if (!ok)
    {
        return nullptr;
    }

    return checkpoint;
}

bool AnimationCheckpoint::_capture(Armature& armature)
{
    if (armature._armatureData == nullptr || !_isSupported(armature))
    {
        return false;
    }

    _armature = &armature;
    _armatureData = armature._armatureData;
    _armatureHash = armature.hashCode;
    _generation = armature._checkpointGeneration;

    _flipX = armature.getFlipX();
    _flipY = armature.getFlipY();
    _slotsDirty = armature._slotsDirty;
    _zOrderDirty = armature._zOrderDirty;
    _animationTimeScale = armature.getAnimation()->timeScale;

    // Published bone poses.
    _bones.reserve(armature.getBones().size());
    for (const auto bone : armature.getBones())
    {
        BoneSnapshot snap;
        snap.name = bone->getName();
        snap.offsetMode = bone->offsetMode;
        snap.offset = bone->offset;
        snap.animationPose = bone->animationPose;
        snap.global = bone->global;
        snap.globalTransformMatrix = bone->globalTransformMatrix;
        snap.visible = bone->getVisible();
        _bones.push_back(std::move(snap));
    }

    // Published slot scene: display, color, zOrder, deform.
    _slots.reserve(armature.getSlots().size());
    for (const auto slot : armature.getSlots())
    {
        SlotSnapshot snap;
        snap.name = slot->getName();
        snap.offset = slot->offset;
        snap.global = slot->global;
        snap.globalTransformMatrix = slot->globalTransformMatrix;
        snap.displayController = slot->displayController;
        snap.color = slot->_colorTransform;
        snap.displayIndex = slot->_displayIndex;
        snap.animationDisplayIndex = slot->_animationDisplayIndex;
        snap.zOrder = slot->_zOrder;
        snap.visible = slot->getVisible();
        snap.blendMode = slot->_blendMode;
        snap.hasDeform = slot->_deformVertices != nullptr && slot->_deformVertices->verticesData != nullptr;
        if (snap.hasDeform)
        {
            snap.verticesData = slot->_deformVertices->verticesData;
            snap.deform = slot->_deformVertices->vertices;
        }
        else
        {
            snap.verticesData = nullptr;
        }
        _slots.push_back(std::move(snap));
    }

    // Full mixing state of every active AnimationState.
    const auto animation = armature.getAnimation();
    _states.reserve(animation->getStates().size());
    for (const auto state : animation->getStates())
    {
        StateSnapshot snap;
        snap.name = state->name;
        snap.group = state->group;
        snap.animationName = state->_animationData->name;
        snap.layer = state->layer;
        snap.playTimes = state->playTimes;
        snap.timeScale = state->timeScale;
        snap.weight = state->weight;
        snap.autoFadeOutTime = state->autoFadeOutTime;
        snap.fadeTotalTime = state->fadeTotalTime;
        snap.actionEnabled = state->actionEnabled;
        snap.additiveBlending = state->additiveBlending;
        snap.displayControl = state->displayControl;
        snap.resetToPose = state->resetToPose;
        snap.playheadState = state->_playheadState;
        snap.fadeState = state->_fadeState;
        snap.subFadeState = state->_subFadeState;
        snap.position = state->_position;
        snap.duration = state->_duration;
        snap.fadeTime = state->_fadeTime;
        snap.time = state->_time;
        snap.fadeProgress = state->_fadeProgress;
        snap.weightResult = state->_weightResult;
        snap.hasZOrderTimeline = state->_zOrderTimeline != nullptr;
        snap.actionPlayState = state->_actionTimeline->playState;
        snap.actionPlayTimes = state->_actionTimeline->currentPlayTimes;
        snap.actionTime = state->_actionTimeline->currentTime;
        snap.actionFrameIndex = state->_actionTimeline->_frameIndex;
        if (snap.hasZOrderTimeline)
        {
            snap.zOrderPlayState = state->_zOrderTimeline->playState;
            snap.zOrderPlayTimes = state->_zOrderTimeline->currentPlayTimes;
            snap.zOrderTime = state->_zOrderTimeline->currentTime;
            snap.zOrderFrameIndex = state->_zOrderTimeline->_frameIndex;
        }
        snap.boneMask = state->_boneMask;
        _states.push_back(std::move(snap));
    }

    _lastStateName = animation->getLastAnimationName();

    // Pending events waiting for the next DragonBones::advanceTime() dispatch.
    if (armature._dragonBones != nullptr)
    {
        _events.reserve(armature._dragonBones->_events.size());
        for (const auto event : armature._dragonBones->_events)
        {
            if (event->armature != &armature)
            {
                continue;
            }

            EventSnapshot snap;
            snap.type = event->type;
            snap.name = event->name;
            snap.stateName = event->animationState != nullptr ? event->animationState->name : "";
            snap.boneName = event->bone != nullptr ? event->bone->getName() : "";
            snap.slotName = event->slot != nullptr ? event->slot->getName() : "";
            snap.time = event->time;
            snap.actionData = event->actionData;
            snap.data = event->data;
            _events.push_back(std::move(snap));
        }
    }

    // Buffered armature actions (Play actions are rejected above, so these are only
    // carried for completeness; they are restored with the same content and order).
    _actions.reserve(armature._actions.size());
    for (const auto event : armature._actions)
    {
        EventSnapshot snap;
        snap.type = event->type;
        snap.name = event->name;
        snap.stateName = event->animationState != nullptr ? event->animationState->name : "";
        snap.boneName = event->bone != nullptr ? event->bone->getName() : "";
        snap.slotName = event->slot != nullptr ? event->slot->getName() : "";
        snap.time = event->time;
        snap.actionData = event->actionData;
        snap.data = event->data;
        _actions.push_back(std::move(snap));
    }

    return true;
}

bool AnimationCheckpoint::restore(Armature& armature) const
{
    static bool busy = false;
    if (busy || _isReentrant(armature))
    {
        return false;
    }

    if (!_validate(armature))
    {
        return false;
    }

    busy = true;
    const auto ok = const_cast<AnimationCheckpoint*>(this)->_restore(armature);
    busy = false;

    return ok;
}

EventObject* AnimationCheckpoint::_buildEvent(
    const EventSnapshot& snap, Armature& armature,
    const std::map<std::string, AnimationState*>& stateByName
)
{
    const auto event = BaseObject::borrowObject<EventObject>();
    event->type = snap.type;
    event->name = snap.name;
    event->time = snap.time;
    event->armature = &armature;
    event->actionData = snap.actionData;
    event->data = snap.data;
    event->bone = snap.boneName.empty() ? nullptr : armature.getBone(snap.boneName);
    event->slot = snap.slotName.empty() ? nullptr : armature.getSlot(snap.slotName);
    if (!snap.stateName.empty())
    {
        const auto iterator = stateByName.find(snap.stateName);
        event->animationState = iterator != stateByName.end() ? iterator->second : nullptr;
    }
    else
    {
        event->animationState = nullptr;
    }

    return event;
}

bool AnimationCheckpoint::_restore(Armature& armature) const
{
    const auto animation = armature.getAnimation();

    // ---- Prechecks: verify the whole plan before mutating anything. ---------------
    for (const auto& snap : _states)
    {
        if (animation->_animations.find(snap.animationName) == animation->_animations.end())
        {
            return false;
        }
    }

    std::map<std::string, Slot*> precheckSlots;
    for (const auto slot : armature.getSlots())
    {
        precheckSlots[slot->getName()] = slot;
    }
    for (const auto& snap : _slots)
    {
        const auto iterator = precheckSlots.find(snap.name);
        if (iterator == precheckSlots.end())
        {
            return false;
        }
        const auto slot = iterator->second;
        if (snap.hasDeform &&
            (slot->_deformVertices == nullptr ||
             slot->_deformVertices->verticesData != snap.verticesData ||
             slot->_deformVertices->vertices.size() != snap.deform.size()))
        {
            return false; // Structural change of the mesh assets.
        }
    }

    for (const auto& snap : _bones)
    {
        if (armature.getBone(snap.name) == nullptr)
        {
            return false;
        }
    }

    // ---- Rebuild the active AnimationStates in the captured order. ----------------
    for (const auto state : animation->_animationStates)
    {
        state->returnToPool();
    }
    animation->_animationStates.clear();
    animation->_lastAnimationState = nullptr;

    std::map<std::string, AnimationState*> stateByName;
    for (const auto& snap : _states)
    {
        const auto animationData = animation->_animations[snap.animationName];

        const auto config = BaseObject::borrowObject<AnimationConfig>();
        config->clear();
        config->animation = animationData->name;
        config->name = snap.name;
        config->group = snap.group;
        config->layer = (int)snap.layer;
        config->playTimes = (int)snap.playTimes;
        config->timeScale = snap.timeScale;
        config->weight = snap.weight;
        config->fadeInTime = snap.fadeTotalTime;
        config->autoFadeOutTime = snap.autoFadeOutTime;
        config->actionEnabled = snap.actionEnabled;
        config->additiveBlending = snap.additiveBlending;
        config->displayControl = snap.displayControl;
        config->resetToPose = snap.resetToPose;
        config->pauseFadeIn = false;
        config->pauseFadeOut = false;
        // The whole state list is rebuilt deterministically; never let a new state
        // fade the previously rebuilt ones out behind our back.
        config->fadeOutMode = AnimationFadeOutMode::None;
        config->duration = -1.0f;
        config->position = 0.0f;

        const auto state = animation->playConfig(config);
        if (state == nullptr)
        {
            config->returnToPool();
            return false;
        }
        config->returnToPool();

        // Overwrite every runtime field with the captured mixing scene.
        state->name = snap.name;
        state->group = snap.group;
        state->layer = snap.layer;
        state->playTimes = snap.playTimes;
        state->timeScale = snap.timeScale;
        state->weight = snap.weight;
        state->autoFadeOutTime = snap.autoFadeOutTime;
        state->fadeTotalTime = snap.fadeTotalTime;
        state->actionEnabled = snap.actionEnabled;
        state->additiveBlending = snap.additiveBlending;
        state->displayControl = snap.displayControl;
        state->resetToPose = snap.resetToPose;
        state->_playheadState = snap.playheadState;
        state->_fadeState = snap.fadeState;
        state->_subFadeState = snap.subFadeState;
        state->_position = snap.position;
        state->_duration = snap.duration;
        state->_fadeTime = snap.fadeTime;
        state->_time = snap.time;
        state->_fadeProgress = snap.fadeProgress;
        state->_weightResult = snap.weightResult;

        // Exact bone mask set (non-recursive: the captured vector is the final set).
        for (const auto& boneName : snap.boneMask)
        {
            state->addBoneMask(boneName, false);
        }
        // addBoneMask() marks the timelines dirty; force a full rebuild so the
        // restored state behaves like a freshly initialized one on its next update.
        state->_timelineDirty = 2;

        // Action timeline cursor (loop scene included). The frame index must be
        // preserved: forcing it to -1 would re-emit the previous loop's frame events.
        const auto actionTimeline = state->_actionTimeline;
        actionTimeline->playState = snap.actionPlayState;
        actionTimeline->currentPlayTimes = snap.actionPlayTimes;
        actionTimeline->currentTime = snap.actionTime;
        actionTimeline->_frameIndex = snap.actionFrameIndex;

        // zOrder timeline cursor.
        if (snap.hasZOrderTimeline)
        {
            if (state->_zOrderTimeline == nullptr)
            {
                return false;
            }
            state->_zOrderTimeline->playState = snap.zOrderPlayState;
            state->_zOrderTimeline->currentPlayTimes = snap.zOrderPlayTimes;
            state->_zOrderTimeline->currentTime = snap.zOrderTime;
            state->_zOrderTimeline->_frameIndex = snap.zOrderFrameIndex;
        }
        else if (state->_zOrderTimeline != nullptr)
        {
            return false;
        }

        stateByName[snap.name] = state;
    }

    // playConfig() inserts states in layer order, which may reorder equal-layer
    // states. The active-state order affects blending and fade removal, so restore
    // the exact captured order (the rebuilt objects are already all in the vector).
    if (animation->_animationStates.size() == _states.size())
    {
        for (std::size_t i = 0; i < _states.size(); ++i)
        {
            const auto iterator = stateByName.find(_states[i].name);
            if (iterator == stateByName.end())
            {
                return false;
            }
            animation->_animationStates[i] = iterator->second;
        }
    }
    else
    {
        return false;
    }

    if (!_lastStateName.empty())
    {
        animation->_lastAnimationState = animation->getState(_lastStateName);
    }

    // ---- Animation / armature scalar scene. --------------------------------------
    animation->timeScale = _animationTimeScale;
    armature.setFlipX(_flipX);
    armature.setFlipY(_flipY);
    armature._slotsDirty = _slotsDirty;
    armature._zOrderDirty = _zOrderDirty;

    // ---- Published bone poses. ---------------------------------------------------
    for (const auto& snap : _bones)
    {
        const auto bone = armature.getBone(snap.name);
        if (bone == nullptr)
        {
            return false;
        }

        bone->offsetMode = snap.offsetMode;
        bone->offset = snap.offset;
        bone->animationPose = snap.animationPose;
        bone->global = snap.global;
        bone->globalTransformMatrix = snap.globalTransformMatrix;
        bone->setVisible(snap.visible);
        bone->_transformDirty = true;
        bone->_childrenTransformDirty = true;
        bone->_cachedFrameIndex = -1;
        bone->_cachedFrameIndices = nullptr;
    }

    // ---- Published slot scene. ---------------------------------------------------
    for (const auto& snap : _slots)
    {
        const auto slot = armature.getSlot(snap.name);
        if (slot == nullptr)
        {
            return false;
        }

        slot->offset = snap.offset;
        slot->global = snap.global;
        slot->globalTransformMatrix = snap.globalTransformMatrix;
        slot->displayController = snap.displayController;
        slot->_colorTransform = snap.color;
        slot->_zOrder = snap.zOrder;
        slot->_visible = snap.visible;
        slot->_blendMode = snap.blendMode;
        slot->_displayIndex = snap.displayIndex;
        slot->_animationDisplayIndex = snap.animationDisplayIndex;
        slot->_displayDirty = true;
        slot->_visibleDirty = true;
        slot->_zOrderDirty = true;
        slot->_colorDirty = true;
        slot->_transformDirty = true;
        slot->_cachedFrameIndex = -1;
        slot->_cachedFrameIndices = nullptr;
        slot->_updateDisplayData();

        if (snap.hasDeform)
        {
            if (slot->_deformVertices == nullptr || slot->_deformVertices->verticesData != snap.verticesData)
            {
                return false; // Structural change of the mesh assets.
            }
            if (slot->_deformVertices->vertices.size() != snap.deform.size())
            {
                return false;
            }
            slot->_deformVertices->vertices = snap.deform;
            slot->_deformVertices->verticesDirty = true;
        }
    }

    // Restore the exact published slot order.
    std::map<std::string, Slot*> slotByName;
    for (const auto slot : armature.getSlots())
    {
        slotByName[slot->getName()] = slot;
    }
    for (std::size_t i = 0; i < _slots.size(); ++i)
    {
        const auto iterator = slotByName.find(_slots[i].name);
        if (iterator == slotByName.end())
        {
            return false;
        }
        armature._slots[i] = iterator->second;
    }

    // ---- Pending armature actions. -----------------------------------------------
    for (const auto event : armature._actions)
    {
        event->returnToPool();
    }
    armature._actions.clear();
    for (const auto& snap : _actions)
    {
        armature._actions.push_back(_buildEvent(snap, armature, stateByName));
    }

    // ---- Pending runtime events: drop post-capture ones, restore captured ones. --
    if (armature._dragonBones != nullptr)
    {
        auto& runtimeEvents = armature._dragonBones->_events;
        std::vector<EventObject*> kept;
        kept.reserve(runtimeEvents.size());
        for (const auto event : runtimeEvents)
        {
            if (event->armature == &armature)
            {
                event->returnToPool();
            }
            else
            {
                // Other armatures keep their content and relative order.
                kept.push_back(event);
            }
        }
        runtimeEvents.swap(kept);

        for (const auto& snap : _events)
        {
            runtimeEvents.push_back(_buildEvent(snap, armature, stateByName));
        }
    }

    // ---- Private uncached evaluation path. ---------------------------------------
    // Shared DragonBonesData cache frames and per-object cachedFrameIndices must
    // never mask the restored pose or get polluted by this instance.
    armature._checkpointUncached = true;
    armature._cacheFrameIndex = -1;

    return true;
}

DRAGONBONES_NAMESPACE_END
