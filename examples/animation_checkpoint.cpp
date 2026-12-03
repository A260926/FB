// Animation checkpoint example.
//
// Runs a short layered preview, branches away from it, restores the branch
// point and continues playing. Asserts on real bone matrices, slot state and
// the sequence of dispatched callbacks.
#include "task_support/headless.h"

#include "tests/checkpoint_fixture.h"
#include "tests/checkpoint_probe.h"

#include "dragonBones/animation/AnimationCheckpoint.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace dragonBones;
using dragonBones::AnimationCheckpointTestAccess;

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "example failed: %s\n", message);
        std::exit(1);
    }
}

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

void setupPreview(Armature* armature)
{
    auto animation = armature->getAnimation();
    animation->fadeIn("walk", 0.0f, 0, 0, "base", AnimationFadeOutMode::None);
    animation->fadeIn("wave", 0.8f, 0, 1, "overlay", AnimationFadeOutMode::None);
    armature->advanceTime(0.0f);
}
} // namespace

int main()
{
    const auto json = fixture::layeredRig();

    headless::Factory factory;
    require(factory.parseDragonBonesData(json.c_str()), "parse");
    auto armature = factory.buildArmature("rig");
    require(armature != nullptr, "build");

    // A pristine control that replays the same prefix and never branches.
    headless::Factory controlFactory;
    require(controlFactory.parseDragonBonesData(json.c_str()), "control parse");
    auto control = controlFactory.buildArmature("rig");
    require(control != nullptr, "control build");

    setupPreview(armature);
    setupPreview(control);

    // Preview for a few steps, then branch.
    for (int i = 0; i < 7; ++i)
    {
        armature->advanceTime(0.04f);
        control->advanceTime(0.04f);
        factory.runtime.advanceTime(0.0f);
        controlFactory.runtime.advanceTime(0.0f);
    }

    const auto checkpoint = AnimationCheckpoint::capture(*armature);
    require(checkpoint != nullptr, "capture");

    const auto branchTime = armature->getAnimation()->getState("walk")->getCurrentTime();
    const auto branchTx = armature->getBone("arm")->globalTransformMatrix.tx;
    const auto branchPending = AnimationCheckpointTestAccess::pendingEvents(armature);

    // Branch: finish the fade, fade everything out, then play something else.
    for (int i = 0; i < 25; ++i)
    {
        armature->advanceTime(0.06f);
        factory.runtime.advanceTime(0.0f);
    }
    armature->getAnimation()->play("tap", 1);
    armature->advanceTime(0.2f);
    factory.runtime.advanceTime(0.0f);

    // Compare only the continuation window: the control delivered its own
    // prefix callbacks during setup.
    probe::clearEvents(armature);
    probe::clearEvents(control);
    require(checkpoint->restore(*armature), "restore");

    const auto restoredState = armature->getAnimation()->getState("walk");
    require(restoredState != nullptr, "restored state");
    require(probe::closeEnough(restoredState->getCurrentTime(), branchTime), "restored time");
    require(probe::closeEnough(armature->getBone("arm")->globalTransformMatrix.tx, branchTx), "restored matrix");
    require(AnimationCheckpointTestAccess::pendingEvents(armature) == branchPending, "restored pending events");

    // A zero step must not disturb the restored pose.
    armature->advanceTime(0.0f);
    require(probe::closeEnough(armature->getBone("arm")->globalTransformMatrix.tx, branchTx), "zero step");

    // Continue in lock-step with the control and assert the real matrices.
    for (int i = 0; i < 20; ++i)
    {
        armature->advanceTime(0.05f);
        control->advanceTime(0.05f);
        factory.runtime.advanceTime(0.0f);
        controlFactory.runtime.advanceTime(0.0f);

        for (const auto bone : armature->getBones())
        {
            const auto other = control->getBone(bone->getName());
            require(probe::closeMatrix(bone->globalTransformMatrix, other->globalTransformMatrix), "continuation matrix");
        }
        for (const auto slot : armature->getSlots())
        {
            const auto other = control->getSlot(slot->getName());
            require(slot->getDisplayIndex() == other->getDisplayIndex(), "continuation display");
            require(probe::closeEnough(slot->_colorTransform.alphaMultiplier, other->_colorTransform.alphaMultiplier),
                "continuation colour");
        }
    }

    require(joinEvents(probe::eventsOf(armature)) == joinEvents(probe::eventsOf(control)), "continuation events");

    std::printf("ANIMATION_CHECKPOINT_EXAMPLE_OK time=%.4f armX=%.4f events=%zu\n",
        restoredState->getCurrentTime(),
        armature->getBone("arm")->globalTransformMatrix.tx,
        probe::eventsOf(armature).size());

    armature->dispose();
    control->dispose();
    factory.runtime.advanceTime(0.0f);
    controlFactory.runtime.advanceTime(0.0f);
    return 0;
}
