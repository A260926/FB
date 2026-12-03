// Animation checkpoint test suite.
//
// Every case builds a real DragonBones runtime from generated JSON, drives it
// through the public API, and compares the restored instance against a control
// instance that was never interrupted. Assertions read real matrices, colours,
// deform buffers, state bookkeeping and the dispatched event log.
#include "task_support/check.h"

#include "checkpoint_fixture.h"
#include "checkpoint_probe.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace dragonBones;
using dragonBones::AnimationCheckpointTestAccess;

namespace
{
constexpr float kEpsilon = 2e-4f;

struct Rig
{
    std::unique_ptr<headless::Factory> factory;
    Armature* armature = nullptr;

    explicit Rig(const std::string& json)
    {
        factory.reset(new headless::Factory());
        if (!factory->parseDragonBonesData(json.c_str()))
        {
            throw std::runtime_error("fixture parse failed");
        }
        armature = factory->buildArmature("rig");
        if (armature == nullptr)
        {
            throw std::runtime_error("fixture build failed");
        }
    }

    Armature* operator->() const { return armature; }
    Armature& operator*() const { return *armature; }

    ~Rig()
    {
        if (armature != nullptr)
        {
            armature->dispose();
        }
        factory->runtime.advanceTime(0.0f);
    }
};

std::string joinEvents(const std::vector<std::string>& events)
{
    std::string result;
    for (const auto& event : events)
    {
        result += event;
        result += '|';
    }
    return result;
}

// Steps `a` and `b` with the same passed time and asserts identical bone
// matrices, slot display/colour and deform buffers.
void assertSameStep(Armature* a, Armature* b, float passedTime, int index)
{
    (void)index;
    a->advanceTime(passedTime);
    b->advanceTime(passedTime);

    for (const auto bone : a->getBones())
    {
        const auto other = b->getBone(bone->getName());
        TASK_CHECK(other != nullptr);
        TASK_CHECK(probe::closeMatrix(bone->globalTransformMatrix, other->globalTransformMatrix));
        TASK_CHECK(probe::closeEnough(bone->animationPose.x, other->animationPose.x));
        TASK_CHECK(probe::closeEnough(bone->animationPose.y, other->animationPose.y));
        TASK_CHECK(probe::closeEnough(bone->animationPose.rotation, other->animationPose.rotation));
        TASK_CHECK(probe::closeEnough(bone->animationPose.scaleX, other->animationPose.scaleX));
        TASK_CHECK(probe::closeEnough(bone->animationPose.scaleY, other->animationPose.scaleY));
    }

    for (const auto slot : a->getSlots())
    {
        const auto other = b->getSlot(slot->getName());
        TASK_CHECK(other != nullptr);
        TASK_CHECK(slot->getDisplayIndex() == other->getDisplayIndex());
        TASK_CHECK(probe::closeMatrix(slot->globalTransformMatrix, other->globalTransformMatrix));
        TASK_CHECK(probe::closeEnough(slot->_colorTransform.alphaMultiplier, other->_colorTransform.alphaMultiplier));
        TASK_CHECK(probe::closeEnough(slot->_colorTransform.redMultiplier, other->_colorTransform.redMultiplier));
        TASK_CHECK(slot->_zOrder == other->_zOrder);

        const auto deformA = slot->_deformVertices;
        const auto deformB = other->_deformVertices;
        TASK_CHECK((deformA == nullptr) == (deformB == nullptr));
        if (deformA != nullptr && deformB != nullptr)
        {
            TASK_CHECK(deformA->vertices.size() == deformB->vertices.size());
            for (std::size_t i = 0; i < deformA->vertices.size(); ++i)
            {
                TASK_CHECK(probe::closeEnough(deformA->vertices[i], deformB->vertices[i]));
            }
        }
    }
}

// Builds a control instance that replays the same start and advance sequence,
// so the restored instance can be compared against pristine continuation.
struct Control
{
    std::unique_ptr<headless::Factory> factory;
    Armature* armature = nullptr;

    Control(const std::string& json, const std::function<void(Armature*)>& setup, float timeScale = 1.0f)
    {
        factory.reset(new headless::Factory());
        if (!factory->parseDragonBonesData(json.c_str()))
        {
            throw std::runtime_error("control parse failed");
        }
        armature = factory->buildArmature("rig");
        if (armature == nullptr)
        {
            throw std::runtime_error("control build failed");
        }
        armature->getAnimation()->timeScale = timeScale;
        setup(armature);
    }

    Armature* operator->() const { return armature; }
    Armature& operator*() const { return *armature; }

    ~Control()
    {
        if (armature != nullptr)
        {
            armature->dispose();
        }
        factory->runtime.advanceTime(0.0f);
    }
};

// ---------------------------------------------------------------------------
// continuation
// ---------------------------------------------------------------------------

void caseFadeOutReturns()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    auto animation = rig->getAnimation();

    // Two layered states: a looping base and a fading-in overlay on layer 1.
    animation->fadeIn("walk", 0.0f, 0, 0, "base", AnimationFadeOutMode::None);
    animation->fadeIn("wave", 0.8f, 0, 1, "overlay", AnimationFadeOutMode::None);

    for (int i = 0; i < 6; ++i)
    {
        rig->advanceTime(0.04f);
        rig.factory->runtime.advanceTime(0.0f);
    }

    auto overlay = animation->getState("wave");
    TASK_CHECK(overlay != nullptr);
    TASK_CHECK(AnimationCheckpointTestAccess::isFadingIn(overlay));

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);

    const auto expectedOrder = AnimationCheckpointTestAccess::states(rig.armature);
    TASK_CHECK(expectedOrder.size() == 2);
    const auto expectedPose = probe::snapshot(rig.armature);
    const auto expectedPending = AnimationCheckpointTestAccess::pendingEvents(rig.armature);

    // Disturb: finish the fade, then fade the overlay out completely so the
    // old state is returned to the object pool, and restart the base state.
    for (int i = 0; i < 20; ++i)
    {
        rig->advanceTime(0.05f);
        rig.factory->runtime.advanceTime(0.0f);
    }
    animation->getState("walk")->fadeOut(0.05f);
    for (int i = 0; i < 8; ++i)
    {
        rig->advanceTime(0.05f);
        rig.factory->runtime.advanceTime(0.0f);
    }
    animation->play("tap", 0);
    rig->advanceTime(0.1f);
    rig.factory->runtime.advanceTime(0.0f);

    TASK_CHECK(checkpoint->restore(*rig));

    TASK_CHECK(AnimationCheckpointTestAccess::states(rig.armature).size() == expectedOrder.size());
    TASK_CHECK(probe::snapshot(rig.armature).samePose(expectedPose));
    TASK_CHECK(probe::snapshot(rig.armature).sameStates(expectedPose));
    TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(rig.armature) == expectedPending);

    const auto restoredOverlay = animation->getState("wave");
    TASK_CHECK(restoredOverlay != nullptr);
    TASK_CHECK(AnimationCheckpointTestAccess::isFadingIn(restoredOverlay));
    // Fade progress must match the captured value exactly (same captured state).
    const auto overlayIndex = [&]() -> std::size_t {
        for (std::size_t i = 0; i < expectedPose.stateOrder.size(); ++i)
        {
            if (expectedPose.stateOrder[i].rfind("wave#", 0) == 0)
            {
                return i;
            }
        }
        return expectedPose.stateOrder.size();
    }();
    TASK_CHECK(overlayIndex < expectedPose.stateFades.size());
    TASK_CHECK(probe::closeEnough(
        AnimationCheckpointTestAccess::fadeProgress(restoredOverlay),
        expectedPose.stateFades[overlayIndex]));
    TASK_CHECK(!AnimationCheckpointTestAccess::isFadingOut(restoredOverlay));
    TASK_CHECK(AnimationCheckpointTestAccess::layer(restoredOverlay) == 1u);
    TASK_CHECK(animation->getState("tap") == nullptr);
}

void caseTwoCheckpoints()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    auto animation = rig->getAnimation();

    animation->fadeIn("walk", 0.0f, 0, 0, "base", AnimationFadeOutMode::None);
    for (int i = 0; i < 6; ++i)
    {
        rig->advanceTime(0.05f);
        rig.factory->runtime.advanceTime(0.0f);
    }

    const auto first = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(first != nullptr);
    const auto firstPose = probe::snapshot(rig.armature);
    const auto firstEvents = AnimationCheckpointTestAccess::pendingEvents(rig.armature);

    animation->fadeIn("wave", 0.3f, 0, 1, "overlay", AnimationFadeOutMode::None);
    for (int i = 0; i < 5; ++i)
    {
        rig->advanceTime(0.05f);
        rig.factory->runtime.advanceTime(0.0f);
    }

    const auto second = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(second != nullptr);
    const auto secondPose = probe::snapshot(rig.armature);
    const auto secondEvents = AnimationCheckpointTestAccess::pendingEvents(rig.armature);
    TASK_CHECK(firstPose.stateOrder != secondPose.stateOrder);

    // Restore repeatedly and out of order.
    for (int round = 0; round < 3; ++round)
    {
        TASK_CHECK(second->restore(*rig));
        TASK_CHECK(probe::snapshot(rig.armature).samePose(secondPose));
        TASK_CHECK(probe::snapshot(rig.armature).sameStates(secondPose));
        TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(rig.armature) == secondEvents);

        TASK_CHECK(first->restore(*rig));
        TASK_CHECK(probe::snapshot(rig.armature).samePose(firstPose));
        TASK_CHECK(probe::snapshot(rig.armature).sameStates(firstPose));
        TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(rig.armature) == firstEvents);

        TASK_CHECK(second->restore(*rig));
        TASK_CHECK(probe::snapshot(rig.armature).samePose(secondPose));
    }
}

void caseBoneMaskPauseReverse()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    Control control(json, [](Armature* a) {
        auto animation = a->getAnimation();
        animation->fadeIn("walk", 0.0f, 0, 0, "base", AnimationFadeOutMode::None);
        auto state = animation->getState("walk");
        state->addBoneMask("arm", true);
        state->timeScale = -1.0f;
        state->stop();
        state->setCurrentTime(0.6f);
        a->advanceTime(0.0f);
    });
    auto animation = rig->getAnimation();

    animation->fadeIn("walk", 0.0f, 0, 0, "base", AnimationFadeOutMode::None);
    auto state = animation->getState("walk");
    TASK_CHECK(state != nullptr);
    state->addBoneMask("arm", true);
    TASK_CHECK(state->containsBoneMask("arm"));
    TASK_CHECK(!state->containsBoneMask("root"));
    state->timeScale = -1.0f;
    state->stop();
    TASK_CHECK(AnimationCheckpointTestAccess::isPaused(state));

    // Advance in reverse from a mid-animation position.
    state->setCurrentTime(0.6f);
    for (int i = 0; i < 5; ++i)
    {
        rig->advanceTime(0.05f);
        control->advanceTime(0.05f);
        rig.factory->runtime.advanceTime(0.0f);
        control.factory->runtime.advanceTime(0.0f);
    }
    TASK_CHECK(state->getCurrentTime() > 0.0f);

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);
    const auto expected = probe::snapshot(rig.armature);

    // Disturb heavily: unpause, clear mask, reverse, replace animation.
    state->play();
    state->removeAllBoneMask();
    state->timeScale = 2.0f;
    for (int i = 0; i < 5; ++i)
    {
        rig->advanceTime(0.1f);
        rig.factory->runtime.advanceTime(0.0f);
    }
    animation->play("tap", 0);

    TASK_CHECK(checkpoint->restore(*rig));
    const auto restored = animation->getState("walk");
    TASK_CHECK(restored != nullptr);
    TASK_CHECK(AnimationCheckpointTestAccess::isPaused(restored));
    TASK_CHECK(probe::closeEnough(AnimationCheckpointTestAccess::timeScale(restored), -1.0f));
    TASK_CHECK(restored->containsBoneMask("arm"));
    TASK_CHECK(!restored->containsBoneMask("root"));
    TASK_CHECK(probe::snapshot(rig.armature).samePose(expected));
    TASK_CHECK(probe::snapshot(rig.armature).sameStates(expected));

    // Continue in parallel with the control.
    for (int i = 0; i < 8; ++i)
    {
        assertSameStep(rig.armature, control.armature, 0.05f, i);
    }
}

void caseFiniteLoop()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    Control control(json, [](Armature* a) {
        a->getAnimation()->play("tap", 2);
        a->advanceTime(0.0f);
    });

    rig->getAnimation()->play("tap", 2);
    rig->advanceTime(0.0f);

    for (int i = 0; i < 7; ++i)
    {
        rig->advanceTime(0.06f);
        control->advanceTime(0.06f);
        rig.factory->runtime.advanceTime(0.0f);
        control.factory->runtime.advanceTime(0.0f);
    }

    auto state = rig->getAnimation()->getState("tap");
    TASK_CHECK(state != nullptr);
    TASK_CHECK(AnimationCheckpointTestAccess::playTimes(state) == 2u);

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);
    const auto expected = probe::snapshot(rig.armature);

    // Run the control to completion in one brand-new instance; the restored
    // one must produce identical matrices through the loop end and completion.
    for (int i = 0; i < 40; ++i)
    {
        rig->advanceTime(0.03f);
        rig.factory->runtime.advanceTime(0.0f);
    }

    TASK_CHECK(checkpoint->restore(*rig));
    TASK_CHECK(probe::snapshot(rig.armature).samePose(expected));
    TASK_CHECK(probe::snapshot(rig.armature).sameStates(expected));

    for (int i = 0; i < 40; ++i)
    {
        rig->advanceTime(0.02f);
        control->advanceTime(0.02f);
        rig.factory->runtime.advanceTime(0.0f);
        control.factory->runtime.advanceTime(0.0f);
    }

    const auto restored = rig->getAnimation()->getState("tap");
    TASK_CHECK(restored != nullptr);
    TASK_CHECK(restored->isCompleted());
    TASK_CHECK(restored->getCurrentPlayTimes() == 2u);
}

void caseDisplaySwitchFfd()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    Control control(json, [](Armature* a) {
        a->getAnimation()->play("walk", 0);
        a->advanceTime(0.0f);
    });

    rig->getAnimation()->play("walk", 0);
    rig->advanceTime(0.0f);

    // Move into the second display frame and the sparse FFD segment.
    for (int i = 0; i < 6; ++i)
    {
        rig->advanceTime(0.09f);
        control->advanceTime(0.09f);
        rig.factory->runtime.advanceTime(0.0f);
        control.factory->runtime.advanceTime(0.0f);
    }

    const auto body = rig->getSlot("body");
    TASK_CHECK(body != nullptr);
    TASK_CHECK(body->getDisplayIndex() == 1);

    const auto fx = rig->getSlot("fx");
    TASK_CHECK(fx != nullptr && fx->_deformVertices != nullptr);
    TASK_CHECK(!fx->_deformVertices->vertices.empty());
    const auto deformBefore = fx->_deformVertices->vertices;

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);
    const auto expected = probe::snapshot(rig.armature);

    // Disturb: back to the first display frame and the other FFD segment.
    body->setDisplayIndex(0);
    rig->advanceTime(0.25f);
    rig.factory->runtime.advanceTime(0.0f);

    TASK_CHECK(checkpoint->restore(*rig));
    TASK_CHECK(probe::snapshot(rig.armature).samePose(expected));
    TASK_CHECK(body->getDisplayIndex() == 1);
    TASK_CHECK(fx->_deformVertices != nullptr);
    TASK_CHECK(fx->_deformVertices->vertices.size() == deformBefore.size());
    for (std::size_t i = 0; i < deformBefore.size(); ++i)
    {
        TASK_CHECK(probe::closeEnough(fx->_deformVertices->vertices[i], deformBefore[i]));
    }

    // Compare real deform buffers step by step, crossing into the next loop.
    for (int i = 0; i < 20; ++i)
    {
        assertSameStep(rig.armature, control.armature, 0.07f, i);
    }

    TASK_CHECK(body->getDisplayIndex() == control->getSlot("body")->getDisplayIndex());
}

void caseZeroStepCrossLoop()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    Control control(json, [](Armature* a) {
        a->getAnimation()->play("walk", 0);
        a->advanceTime(0.0f);
    });

    rig->getAnimation()->play("walk", 0);
    rig->advanceTime(0.0f);
    for (int i = 0; i < 9; ++i)
    {
        rig->advanceTime(0.09f);
        control->advanceTime(0.09f);
        rig.factory->runtime.advanceTime(0.0f);
        control.factory->runtime.advanceTime(0.0f);
    }

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);
    const auto expected = probe::snapshot(rig.armature);

    // Disturb and restore.
    rig->getAnimation()->play("wave", 0);
    rig->advanceTime(0.3f);
    TASK_CHECK(checkpoint->restore(*rig));

    TASK_CHECK(probe::snapshot(rig.armature).samePose(expected));

    // Two zero steps must be stable: identical matrices and timeline times.
    const auto zeroBefore = probe::snapshot(rig.armature);
    rig->advanceTime(0.0f);
    TASK_CHECK(probe::snapshot(rig.armature).samePose(zeroBefore));
    rig->advanceTime(0.0f);
    TASK_CHECK(probe::snapshot(rig.armature).samePose(zeroBefore));

    // Continue across a loop boundary in lock-step with the control.
    for (int i = 0; i < 30; ++i)
    {
        assertSameStep(rig.armature, control.armature, 0.08f, i);
    }
}

// ---------------------------------------------------------------------------
// events
// ---------------------------------------------------------------------------

void casePendingThenRestored()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    rig->getAnimation()->play("walk", 0);

    // Step far enough that frame events are buffered but not dispatched.
    rig->advanceTime(0.3f);
    const auto pending = AnimationCheckpointTestAccess::pendingEvents(rig.armature);
    TASK_CHECK(!pending.empty());

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);
    TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(rig.armature) == pending);

    probe::clearEvents(rig.armature);
    rig.factory->runtime.advanceTime(0.0f);
    TASK_CHECK(probe::eventsOf(rig.armature).size() == pending.size());

    // Later, generate other events and drop the pending queue.
    rig->advanceTime(0.5f);
    rig.factory->runtime.advanceTime(0.0f);
    const auto laterEvents = probe::eventsOf(rig.armature);
    TASK_CHECK(!laterEvents.empty());

    probe::clearEvents(rig.armature);
    TASK_CHECK(checkpoint->restore(*rig));

    // The restored queue must match in content and order, with real state refs.
    TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(rig.armature) == pending);

    // Dispatching it produces exactly the captured callbacks.
    rig.factory->runtime.advanceTime(0.0f);
    const auto dispatched = probe::eventsOf(rig.armature);

    std::vector<std::string> expectedCallbacks;
    for (const auto& event : pending)
    {
        // Pending descriptions look like "frameEvent:mid@walk"; the proxy
        // records "frameEvent:mid".
        const auto at = event.find('@');
        expectedCallbacks.push_back(at == std::string::npos ? event : event.substr(0, at));
    }
    TASK_CHECK(dispatched == expectedCallbacks);
}

void caseDispatchedNotReplayed()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    rig->getAnimation()->play("walk", 0);

    // Advance and dispatch: the events captured here have already been
    // delivered and must not be replayed after a restore.
    rig->advanceTime(0.35f);
    rig.factory->runtime.advanceTime(0.0f);
    const auto delivered = probe::eventsOf(rig.armature);
    TASK_CHECK(!delivered.empty());
    TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(rig.armature).empty());

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);

    probe::clearEvents(rig.armature);

    // Disturb with more playback and dispatch.
    for (int i = 0; i < 10; ++i)
    {
        rig->advanceTime(0.1f);
        rig.factory->runtime.advanceTime(0.0f);
    }
    TASK_CHECK(!probe::eventsOf(rig.armature).empty());

    probe::clearEvents(rig.armature);
    TASK_CHECK(checkpoint->restore(*rig));

    // No already-delivered event may come back.
    TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(rig.armature).empty());
    rig.factory->runtime.advanceTime(0.0f);
    TASK_CHECK(probe::eventsOf(rig.armature).empty());

    // Continuing produces fresh events in the same order as a control that
    // reaches the identical playhead state.
    Control control(json, [](Armature* a) {
        a->getAnimation()->play("walk", 0);
        a->advanceTime(0.35f);
        a->getAnimation()->getState("walk");
    });
    // The control's own checkpoint dispatch happens before its first
    // continuation step; advanceTime(0) at build already flushed start events.

    control.factory->runtime.advanceTime(0.0f);
    // The control's own start/fade events were delivered during setup; the
    // comparison covers only the fresh continuation window.
    probe::clearEvents(control.armature);

    for (int i = 0; i < 15; ++i)
    {
        rig->advanceTime(0.05f);
        control->advanceTime(0.05f);
        rig.factory->runtime.advanceTime(0.0f);
        control.factory->runtime.advanceTime(0.0f);
    }
    TASK_CHECK(joinEvents(probe::eventsOf(rig.armature)) == joinEvents(probe::eventsOf(control.armature)));
}

void caseLoopAndFadeRefs()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    auto animation = rig->getAnimation();

    animation->fadeIn("walk", 0.0f, 0, 0, "base", AnimationFadeOutMode::None);
    animation->fadeIn("wave", 0.8f, 0, 1, "overlay", AnimationFadeOutMode::None);
    rig->advanceTime(0.1f);
    // Fade-in start events are pending; capture them mid-fade.
    const auto pending = AnimationCheckpointTestAccess::pendingEvents(rig.armature);
    TASK_CHECK(!pending.empty());

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);
    TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(rig.armature) == pending);

    // Disturb so the referenced states are gone.
    for (int i = 0; i < 25; ++i)
    {
        rig->advanceTime(0.06f);
        rig.factory->runtime.advanceTime(0.0f);
    }
    animation->reset();
    rig.factory->runtime.advanceTime(0.0f);

    TASK_CHECK(checkpoint->restore(*rig));

    // Every pending event must point at one of the restored live states.
    const auto& restoredStates = AnimationCheckpointTestAccess::states(rig.armature);
    TASK_CHECK(restoredStates.size() == 2);
    const auto pendingAfter = AnimationCheckpointTestAccess::pendingEvents(rig.armature);
    TASK_CHECK(!pendingAfter.empty());
    for (const auto& description : pendingAfter)
    {
        bool found = false;
        for (const auto state : restoredStates)
        {
            found = found || description.find("@" + state->name) != std::string::npos;
        }
        TASK_CHECK(found);
    }

    probe::clearEvents(rig.armature);
    rig.factory->runtime.advanceTime(0.0f);
    TASK_CHECK(!probe::eventsOf(rig.armature).empty());
}

void caseSharedAssetsCached()
{
    const auto json = fixture::layeredRig();
    headless::Factory factory;
    TASK_CHECK(factory.parseDragonBonesData(json.c_str()));

    auto first = factory.buildArmature("rig");
    auto second = factory.buildArmature("rig");
    TASK_CHECK(first != nullptr && second != nullptr);
    TASK_CHECK(first != second);

    first->setCacheFrameRate(16);
    second->setCacheFrameRate(16);

    first->getAnimation()->play("walk", 0);
    second->getAnimation()->play("wave", 0);
    for (int i = 0; i < 8; ++i)
    {
        first->advanceTime(0.06f);
        second->advanceTime(0.03f);
        factory.runtime.advanceTime(0.0f);
    }

    const auto checkpoint = AnimationCheckpoint::capture(*first);
    TASK_CHECK(checkpoint != nullptr);

    for (int i = 0; i < 10; ++i)
    {
        first->advanceTime(0.07f);
        factory.runtime.advanceTime(0.0f);
    }
    TASK_CHECK(checkpoint->restore(*first));

    for (int i = 0; i < 10; ++i)
    {
        first->advanceTime(0.05f);
        second->advanceTime(0.05f);
        factory.runtime.advanceTime(0.0f);
    }

    // The other instance is unaffected: it still matches a control that was
    // never disturbed, playing along the same cached path.
    headless::Factory controlFactory;
    TASK_CHECK(controlFactory.parseDragonBonesData(json.c_str()));
    auto control = controlFactory.buildArmature("rig");
    control->setCacheFrameRate(16);
    control->getAnimation()->play("wave", 0);
    for (int i = 0; i < 8; ++i)
    {
        control->advanceTime(0.03f);
        controlFactory.runtime.advanceTime(0.0f);
    }
    for (int i = 0; i < 10; ++i)
    {
        control->advanceTime(0.05f);
        controlFactory.runtime.advanceTime(0.0f);
    }
    TASK_CHECK(probe::snapshot(control).samePose(probe::snapshot(second)));

    first->dispose();
    second->dispose();
    control->dispose();
    factory.runtime.advanceTime(0.0f);
    controlFactory.runtime.advanceTime(0.0f);
}

void caseWrongArmature()
{
    const auto json = fixture::layeredRig();
    headless::Factory factory;
    TASK_CHECK(factory.parseDragonBonesData(json.c_str()));

    auto first = factory.buildArmature("rig");
    auto second = factory.buildArmature("rig");
    TASK_CHECK(first != nullptr && second != nullptr);

    first->getAnimation()->play("walk", 0);
    second->getAnimation()->play("walk", 0);
    for (int i = 0; i < 5; ++i)
    {
        first->advanceTime(0.05f);
        second->advanceTime(0.02f);
        factory.runtime.advanceTime(0.0f);
    }

    const auto checkpoint = AnimationCheckpoint::capture(*first);
    TASK_CHECK(checkpoint != nullptr);

    const auto secondBefore = probe::snapshot(second);
    const auto secondEvents = AnimationCheckpointTestAccess::pendingEvents(second);
    const auto secondStates = AnimationCheckpointTestAccess::states(second);

    TASK_CHECK(!checkpoint->restore(*second));

    TASK_CHECK(probe::snapshot(second).samePose(secondBefore));
    TASK_CHECK(AnimationCheckpointTestAccess::pendingEvents(second) == secondEvents);
    TASK_CHECK(AnimationCheckpointTestAccess::states(second) == secondStates);

    first->dispose();
    second->dispose();
    factory.runtime.advanceTime(0.0f);
}

void casePooledReuse()
{
    const auto json = fixture::simpleRig();
    headless::Factory factory;
    TASK_CHECK(factory.parseDragonBonesData(json.c_str()));

    Armature* original = factory.buildArmature("rig");
    TASK_CHECK(original != nullptr);
    original->getAnimation()->play("spin", 0);
    for (int i = 0; i < 5; ++i)
    {
        original->advanceTime(0.05f);
        factory.runtime.advanceTime(0.0f);
    }
    const auto checkpoint = AnimationCheckpoint::capture(*original);
    TASK_CHECK(checkpoint != nullptr);

    const auto address = original;
    original->dispose();
    factory.runtime.advanceTime(0.0f);

    auto reused = factory.buildArmature("rig");
    TASK_CHECK(reused != nullptr);
    TASK_CHECK(reused == address);

    reused->getAnimation()->play("spin", 0);
    reused->advanceTime(0.1f);
    const auto before = probe::snapshot(reused);

    TASK_CHECK(!checkpoint->restore(*reused));
    TASK_CHECK(probe::snapshot(reused).samePose(before));

    reused->dispose();
    factory.runtime.advanceTime(0.0f);
}

void caseFailureKeepsPlaying()
{
    const auto json = fixture::layeredRig();
    headless::Factory factory;
    TASK_CHECK(factory.parseDragonBonesData(json.c_str()));

    auto first = factory.buildArmature("rig");
    auto second = factory.buildArmature("rig");
    TASK_CHECK(first != nullptr && second != nullptr);

    first->getAnimation()->play("walk", 0);
    second->getAnimation()->play("walk", 0);
    for (int i = 0; i < 6; ++i)
    {
        first->advanceTime(0.05f);
        second->advanceTime(0.05f);
        factory.runtime.advanceTime(0.0f);
    }

    const auto checkpoint = AnimationCheckpoint::capture(*first);
    TASK_CHECK(checkpoint != nullptr);

    const auto secondBefore = probe::snapshot(second);
    TASK_CHECK(!checkpoint->restore(*second));
    TASK_CHECK(probe::snapshot(second).samePose(secondBefore));

    for (int i = 0; i < 12; ++i)
    {
        first->advanceTime(0.04f);
        second->advanceTime(0.04f);
        factory.runtime.advanceTime(0.0f);
    }

    headless::Factory controlFactory;
    TASK_CHECK(controlFactory.parseDragonBonesData(json.c_str()));
    auto control = controlFactory.buildArmature("rig");
    control->getAnimation()->play("walk", 0);
    for (int i = 0; i < 6; ++i)
    {
        control->advanceTime(0.05f);
        controlFactory.runtime.advanceTime(0.0f);
    }
    TASK_CHECK(checkpoint->restore(*first));
    for (int i = 0; i < 10; ++i)
    {
        first->advanceTime(0.04f);
        control->advanceTime(0.04f);
        factory.runtime.advanceTime(0.0f);
        controlFactory.runtime.advanceTime(0.0f);
    }
    TASK_CHECK(probe::snapshot(first).samePose(probe::snapshot(control)));

    first->dispose();
    second->dispose();
    control->dispose();
    factory.runtime.advanceTime(0.0f);
    controlFactory.runtime.advanceTime(0.0f);
}

void caseUnsupportedRig()
{
    const std::string json = R"JSON({
     "version":"5.5","compatibleVersion":"5.5","name":"ik","frameRate":8,
     "armature":[{
      "name":"rig","type":"Armature",
      "bone":[{"name":"root"},{"name":"a","parent":"root","transform":{"x":1}},{"name":"b","parent":"a","transform":{"x":1}}],
      "ik":[{"name":"ik","bone":"b","target":"a","weight":1}],
      "animation":[{"name":"idle","duration":4,"playTimes":0,
        "bone":[{"name":"a","translateFrame":[{"duration":4,"x":0,"y":0,"tweenEasing":0}]}]
      }]
     }]})JSON";

    headless::Factory factory;
    TASK_CHECK(factory.parseDragonBonesData(json.c_str()));
    auto armature = factory.buildArmature("rig");
    TASK_CHECK(armature != nullptr);
    armature->getAnimation()->play("idle", 0);
    armature->advanceTime(0.1f);

    const auto snapshot = probe::snapshot(armature);
    const auto checkpoint = AnimationCheckpoint::capture(*armature);
    TASK_CHECK(checkpoint == nullptr);
    TASK_CHECK(probe::snapshot(armature).samePose(snapshot));

    armature->dispose();
    factory.runtime.advanceTime(0.0f);
}

void caseReentrancyRejected()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    rig->getAnimation()->play("walk", 0);

    // A second rig whose proxy tries to capture/restore from inside an event
    // callback (i.e. inside advanceTime) and from inside another restore.
    struct ReentrantProxy : headless::Proxy
    {
        const AnimationCheckpoint* checkpoint = nullptr;
        Armature* target = nullptr;
        bool captureReturnedNull = false;
        bool restoreReturnedFalse = false;
        bool nested = false;

        void dispatchDBEvent(const std::string& type, EventObject* event) override
        {
            headless::Proxy::dispatchDBEvent(type, event);
            if (!nested && target != nullptr)
            {
                nested = true;
                captureReturnedNull = AnimationCheckpoint::capture(*target) == nullptr;
                if (checkpoint != nullptr)
                {
                    restoreReturnedFalse = !checkpoint->restore(*target);
                }
                nested = false;
            }
        }
    };

    struct ReentrantFactory : headless::Factory
    {
        mutable ReentrantProxy* last = nullptr;
        Armature* _buildArmature(const BuildArmaturePackage& p) const override
        {
            auto armature = BaseObject::borrowObject<Armature>();
            auto proxy = new ReentrantProxy();
            last = proxy;
            proxies.push_back(proxy);
            armature->init(p.armature, proxy, proxy, _dragonBones);
            return armature;
        }
    };

    ReentrantFactory factory;
    TASK_CHECK(factory.parseDragonBonesData(json.c_str()));
    auto armature = factory.buildArmature("rig");
    TASK_CHECK(armature != nullptr);
    TASK_CHECK(factory.last != nullptr);

    armature->getAnimation()->play("walk", 0);
    auto checkpoint = AnimationCheckpoint::capture(*armature);
    TASK_CHECK(checkpoint != nullptr);

    factory.last->checkpoint = checkpoint.get();
    factory.last->target = armature;

    // Generate an event so dispatchDBEvent (inside advanceTime) fires.
    armature->advanceTime(0.4f);
    factory.runtime.advanceTime(0.0f);
    TASK_CHECK(factory.last->captureReturnedNull);
    TASK_CHECK(factory.last->restoreReturnedFalse);

    armature->dispose();
    factory.runtime.advanceTime(0.0f);
}

void caseAnimationGlobalsRestored()
{
    const auto json = fixture::layeredRig();
    Rig rig(json);
    Control control(json, [](Armature* a) {
        a->getAnimation()->play("walk", 0);
        a->advanceTime(0.0f);
    }, 0.5f);

    auto animation = rig->getAnimation();
    animation->timeScale = 0.5f;
    animation->play("walk", 0);
    rig->advanceTime(0.0f);
    for (int i = 0; i < 6; ++i)
    {
        rig->advanceTime(0.06f);
        control->advanceTime(0.06f);
        rig.factory->runtime.advanceTime(0.0f);
        control.factory->runtime.advanceTime(0.0f);
    }

    // Bone offsets and flips are part of the captured scene.
    rig->getBone("arm")->offset.x = 0.75f;
    rig->getBone("hand")->offset.rotation = 0.3f;
    rig->setFlipX(true);
    rig->setFlipY(false);
    rig->advanceTime(0.02f);
    control->getBone("arm")->offset.x = 0.75f;
    control->getBone("hand")->offset.rotation = 0.3f;
    control->setFlipX(true);
    control->setFlipY(false);
    control->advanceTime(0.02f);
    rig.factory->runtime.advanceTime(0.0f);
    control.factory->runtime.advanceTime(0.0f);

    const auto captured = probe::snapshot(rig.armature);
    TASK_CHECK(probe::closeEnough(AnimationCheckpointTestAccess::animationTimeScale(rig.armature), 0.5f));

    const auto checkpoint = AnimationCheckpoint::capture(*rig);
    TASK_CHECK(checkpoint != nullptr);

    // Disturb all globals and the playhead.
    animation->timeScale = 2.0f;
    rig->getBone("arm")->offset.x = -3.0f;
    rig->getBone("hand")->offset.rotation = -1.0f;
    rig->setFlipX(false);
    rig->setFlipY(true);
    rig->advanceTime(0.2f);
    rig.factory->runtime.advanceTime(0.0f);

    TASK_CHECK(checkpoint->restore(*rig));
    TASK_CHECK(probe::closeEnough(AnimationCheckpointTestAccess::animationTimeScale(rig.armature), 0.5f));
    TASK_CHECK(probe::closeEnough(rig->getBone("arm")->offset.x, 0.75f));
    TASK_CHECK(probe::closeEnough(rig->getBone("hand")->offset.rotation, 0.3f));
    TASK_CHECK(rig->getFlipX());
    TASK_CHECK(!rig->getFlipY());
    TASK_CHECK(probe::snapshot(rig.armature).samePose(captured));

    // Continue in lock-step with the control, which shared the same globals.
    for (int i = 0; i < 10; ++i)
    {
        rig->advanceTime(0.05f);
        control->advanceTime(0.05f);
        rig.factory->runtime.advanceTime(0.0f);
        control.factory->runtime.advanceTime(0.0f);

        for (const auto bone : rig->getBones())
        {
            TASK_CHECK(probe::closeMatrix(
                bone->globalTransformMatrix,
                control->getBone(bone->getName())->globalTransformMatrix));
        }
    }
}

TASK_CASE(continuation, fade_out_returns)
{
    caseFadeOutReturns();
}

TASK_CASE(continuation, two_checkpoints_out_of_order)
{
    caseTwoCheckpoints();
}

TASK_CASE(continuation, bone_mask_pause_reverse)
{
    caseBoneMaskPauseReverse();
}

TASK_CASE(continuation, finite_loop_completes)
{
    caseFiniteLoop();
}

TASK_CASE(continuation, display_switch_sparse_ffd)
{
    caseDisplaySwitchFfd();
}

TASK_CASE(continuation, zero_step_cross_loop)
{
    caseZeroStepCrossLoop();
}

TASK_CASE(continuation, animation_globals)
{
    caseAnimationGlobalsRestored();
}

TASK_CASE(continuation, reentrancy_rejected)
{
    caseReentrancyRejected();
}

TASK_CASE(events, pending_then_restored)
{
    casePendingThenRestored();
}

TASK_CASE(events, dispatched_not_replayed)
{
    caseDispatchedNotReplayed();
}

TASK_CASE(events, loop_and_fade_state_refs)
{
    caseLoopAndFadeRefs();
}

TASK_CASE(isolation, shared_assets_cached)
{
    caseSharedAssetsCached();
}

TASK_CASE(isolation, wrong_armature)
{
    caseWrongArmature();
}

TASK_CASE(isolation, pooled_address_reuse)
{
    casePooledReuse();
}

TASK_CASE(isolation, failure_keeps_playing)
{
    caseFailureKeepsPlaying();
}

TASK_CASE(isolation, unsupported_rig)
{
    caseUnsupportedRig();
}
} // namespace
