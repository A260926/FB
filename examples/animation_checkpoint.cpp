// AnimationCheckpoint example: preview a divergent branch, restore to the
// checkpoint, then continue. Asserts against the real bone matrices and the
// actual delivered event callback sequence. Built as a standalone executable
// (it keeps its own main() on purpose).

#include "task_support/headless.h"
#include "dragonBones/animation/AnimationCheckpoint.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace dragonBones;

namespace
{

// Same constraint-free rig used by the test suite: bone tween, color, display
// switching, sparse FFD, zOrder and frame events.
const char* RIG_JSON = R"JSON(
{"version":"5.5","compatibleVersion":"5.5","name":"cpexample","frameRate":4,
 "armature":[{"name":"rig","type":"Armature",
  "bone":[{"name":"root"},{"name":"tip","parent":"root","transform":{"x":1,"y":0}}],
  "slot":[{"name":"img","parent":"root","displayIndex":0},
          {"name":"meshSlot","parent":"tip","displayIndex":0}],
  "skin":[{"name":"default","slot":[
    {"name":"img","display":[{"name":"i0","type":"image"},{"name":"i1","type":"image"}]},
    {"name":"meshSlot","display":[{"name":"m","type":"mesh",
      "vertices":[0,0, 2,0, 2,2, 0,2],
      "uvs":[0,0, 1,0, 1,1, 0,1],
      "triangles":[0,1,2, 0,2,3]}]}
  ]}],
  "animation":[
    {"name":"move","duration":4,"playTimes":0,
     "bone":[{"name":"root","translateFrame":[
       {"duration":2,"x":0,"y":0,"tweenEasing":0},
       {"duration":2,"x":4,"y":0,"tweenEasing":0}]}],
     "slot":[{"name":"img","displayFrame":[
       {"duration":2,"value":0},{"duration":2,"value":1}],
       "colorFrame":[
       {"duration":2,"value":{"aM":100,"rM":100,"gM":100,"bM":100},"tweenEasing":0},
       {"duration":2,"value":{"aM":50,"rM":80,"gM":60,"bM":40}}]}],
     "ffd":[{"name":"m","slot":"meshSlot","frame":[
       {"duration":2,"vertices":[0,0, 0,0, 0,0, 0,0],"offset":0,"tweenEasing":0},
       {"duration":2,"vertices":[3,3],"offset":4}]}],
     "zOrder":{"frame":[{"duration":2},{"duration":2,"zOrder":[1,-1]}]},
     "frame":[{"duration":2,"event":"ping"},{"duration":2,"event":"pong"}]},
    {"name":"preview","duration":4,"playTimes":1,
     "bone":[{"name":"tip","rotateFrame":[
       {"duration":2,"rotate":0,"tweenEasing":0},
       {"duration":2,"rotate":90}]}]}
  ]}]}
)JSON";

constexpr float EPS = 2e-4f;

void require(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "EXAMPLE FAILED: " << message << "\n";
        std::exit(1);
    }
}

void step(Armature* armature, headless::Factory& factory, float seconds)
{
    armature->advanceTime(seconds);
    factory.runtime.advanceTime(0.0f); // dispatch queued events, advance no clock
}

struct Sample
{
    float rootTx;
    float tipB;
    int displayIndex;
    float alpha;
};

Sample sample(Armature* armature)
{
    Sample out;
    out.rootTx = armature->getBone("root")->globalTransformMatrix.tx;
    out.tipB = armature->getBone("tip")->globalTransformMatrix.b;
    const auto img = armature->getSlot("img");
    out.displayIndex = img->getDisplayIndex();
    out.alpha = img->_colorTransform.alphaMultiplier;
    return out;
}

void requireSame(const Sample& reference, const Sample& actual, const std::string& where)
{
    require(std::fabs(reference.rootTx - actual.rootTx) <= EPS, where + ": root matrix");
    require(std::fabs(reference.tipB - actual.tipB) <= EPS, where + ": tip rotation");
    require(reference.displayIndex == actual.displayIndex, where + ": display index");
    require(std::fabs(reference.alpha - actual.alpha) <= EPS, where + ": color");
}

} // namespace

int main()
{
    headless::Factory factory;
    require(factory.parseDragonBonesData(RIG_JSON), "data must parse");

    auto reference = factory.buildArmature("rig");
    auto player = factory.buildArmature("rig");
    auto referenceProxy = static_cast<headless::Proxy*>(reference->getProxy());
    auto playerProxy = static_cast<headless::Proxy*>(player->getProxy());

    reference->getAnimation()->play("move", 0);
    player->getAnimation()->play("move", 0);

    // ---- Reach the checkpoint moment on both armatures identically. --------------
    // Update without flushing the runtime event queue, so frame/fade events produced
    // so far are still pending when the checkpoint is taken.
    const float prefix[] = {0.25f, 0.5f, 0.25f};
    for (const auto seconds : prefix)
    {
        reference->advanceTime(seconds);
        player->advanceTime(seconds);
    }

    const auto checkpoint = AnimationCheckpoint::capture(*player);
    require(checkpoint != nullptr, "capture must succeed for a supported scene");
    requireSame(sample(reference), sample(player), "at capture moment");
    require(referenceProxy->events.empty() && playerProxy->events.empty(),
            "events must still be queued, not delivered, at capture");

    // Flush the identical queued block on both armatures and remember its content.
    factory.runtime.advanceTime(0.0f);
    const std::vector<std::string> referenceQueuedBlock = referenceProxy->events;
    require(!referenceQueuedBlock.empty(), "a queued event block must exist");
    require(referenceProxy->events == playerProxy->events,
            "both armatures must have queued identical events");

    // ---- Preview a divergent branch: a one-shot animation on another layer. ------
    player->getAnimation()->fadeIn("preview", 0.5f, 1, 1);
    const float previewSteps[] = {0.25f, 0.5f, 0.5f};
    for (const auto seconds : previewSteps)
    {
        step(player, factory, seconds);
    }
    const auto previewSample = sample(player);
    const auto previewEvents = playerProxy->events.size();
    std::cout << "preview branch: rootTx=" << previewSample.rootTx
              << " tipB=" << previewSample.tipB
              << " callbacks=" << previewEvents << "\n";
    require(player->getAnimation()->getState("preview") != nullptr,
            "preview branch must be playing its own animation");

    // ---- Restore: the preview is discarded and the checkpoint scene returns. -----
    const auto divergentEventCount = playerProxy->events.size();
    require(checkpoint->restore(*player), "restore onto the same living armature");
    require(player->getAnimation()->getState("preview") == nullptr,
            "restored scene must not contain the preview state");
    require(player->getAnimation()->getState("move") != nullptr,
            "restored scene must contain the captured move state");
    requireSame(sample(reference), sample(player), "immediately after restore");

    // The post-capture preview events stay in the log, but the captured queued block
    // is delivered again afterwards with identical content and order.
    factory.runtime.advanceTime(0.0f);
    require(playerProxy->events.size() ==
            divergentEventCount + referenceQueuedBlock.size(),
            "only the captured queued block may be re-dispatched");
    for (std::size_t i = 0; i < referenceQueuedBlock.size(); ++i)
    {
        require(playerProxy->events[divergentEventCount + i] == referenceQueuedBlock[i],
                "restored queued events must match in content and order");
    }

    // advanceTime(0) on the armature must be a stable no-op for the published pose.
    const auto beforeZero = sample(player);
    player->advanceTime(0.0f);
    requireSame(beforeZero, sample(player), "after a zero-length step");

    // ---- Continue: identical control sequence as the uninterrupted reference. ---
    // Rebase both callback logs onto the same point, then compare only the suffix.
    referenceProxy->events.clear();
    playerProxy->events.clear();
    const float suffix[] = {0.25f, 0.5f, 0.75f, 1.0f, 0.3f, 0.9f, 1.0f};
    for (const auto seconds : suffix)
    {
        step(reference, factory, seconds);
        step(player, factory, seconds);
        requireSame(sample(reference), sample(player), "continuing after restore");
    }

    // Real callback sequences match, including loop/frame/fade events in order.
    require(referenceProxy->events.size() == playerProxy->events.size(),
            "callback count must match after identical continuation");
    for (std::size_t i = 0; i < referenceProxy->events.size(); ++i)
    {
        require(referenceProxy->events[i] == playerProxy->events[i],
                "callback order and content must match");
    }

    // ---- A checkpoint cannot follow a disposed, pool-reused armature. ------------
    const auto storageAddress = static_cast<void*>(player);
    player->dispose();
    factory.runtime.advanceTime(0.0f);
    const auto reborn = factory.buildArmature("rig");
    require(static_cast<void*>(reborn) == storageAddress,
            "the pool must hand back the same storage for this example");
    require(!checkpoint->restore(*reborn),
            "a stale-generation checkpoint must be rejected after pool reuse");

    reference->dispose();
    reborn->dispose();
    factory.runtime.advanceTime(0.0f);

    std::cout << "ANIMATION_CHECKPOINT_EXAMPLE_OK ("
              << referenceProxy->events.size() << " matched callbacks)\n";
    return 0;
}
