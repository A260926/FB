#include "task_support/check.h"
#include "task_support/headless.h"
#include "dragonBones/animation/AnimationCheckpoint.h"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace dragonBones;

namespace
{

// ---------------------------------------------------------------------------
// Shared headless runtime with an event-recording proxy.
// ---------------------------------------------------------------------------

struct RecProxy : headless::Proxy
{
    // "type|name|animationStateName" for every actually delivered callback.
    std::vector<std::string> records;
    void dispatchDBEvent(const std::string& type, EventObject* e) override
    {
        headless::Proxy::dispatchDBEvent(type, e);
        const auto stateName = e->animationState != nullptr ? e->animationState->name : "";
        records.push_back(type + "|" + e->name + "|" + stateName);
    }
};

struct TestFactory : headless::Factory
{
    mutable RecProxy* lastProxy = nullptr;
    Armature* _buildArmature(const BuildArmaturePackage& p) const override
    {
        const auto a = BaseObject::borrowObject<Armature>();
        lastProxy = new RecProxy();
        proxies.push_back(lastProxy);
        a->init(p.armature, lastProxy, lastProxy, _dragonBones);
        return a;
    }
};

// A rich but constraint-free rig: two bones, an image slot with two displays
// and a mesh slot with sparse FFD, plus zOrder / color / display / frame events.
const char* RIG_JSON = R"JSON(
{"version":"5.5","compatibleVersion":"5.5","name":"cprig","frameRate":4,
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
    {"name":"finite","duration":4,"playTimes":2,
     "bone":[{"name":"root","translateFrame":[
       {"duration":2,"x":0,"y":0,"tweenEasing":0},
       {"duration":2,"x":4,"y":0,"tweenEasing":0}]}],
     "frame":[{"duration":2,"event":"tick"}]},
    {"name":"idle","duration":4,"playTimes":0,
     "bone":[{"name":"tip","rotateFrame":[
       {"duration":2,"rotate":0,"tweenEasing":0},
       {"duration":2,"rotate":90}]}]}
  ]}]}
)JSON";

struct Pose
{
    float rootTx, rootTy, tipA, tipB;
    float alpha, red;
    int displayIndex;
    std::vector<float> deform;
};

Pose capturePose(Armature* a)
{
    Pose p;
    const auto root = a->getBone("root");
    const auto tip = a->getBone("tip");
    p.rootTx = root->globalTransformMatrix.tx;
    p.rootTy = root->globalTransformMatrix.ty;
    p.tipA = tip->globalTransformMatrix.a;
    p.tipB = tip->globalTransformMatrix.b;
    const auto img = a->getSlot("img");
    p.alpha = img->_colorTransform.alphaMultiplier;
    p.red = img->_colorTransform.redMultiplier;
    p.displayIndex = img->getDisplayIndex();
    const auto mesh = static_cast<headless::CpuSlot*>(a->getSlot("meshSlot"));
    if (mesh->_deformVertices != nullptr)
    {
        p.deform = mesh->_deformVertices->vertices;
    }
    return p;
}

void assertPoseEqual(const Pose& ref, const Pose& got)
{
    const float EPS = 2e-4f;
    TASK_CHECK(std::fabs(ref.rootTx - got.rootTx) <= EPS);
    TASK_CHECK(std::fabs(ref.rootTy - got.rootTy) <= EPS);
    TASK_CHECK(std::fabs(ref.tipA - got.tipA) <= EPS);
    TASK_CHECK(std::fabs(ref.tipB - got.tipB) <= EPS);
    TASK_CHECK(std::fabs(ref.alpha - got.alpha) <= EPS);
    TASK_CHECK(std::fabs(ref.red - got.red) <= EPS);
    TASK_CHECK(ref.displayIndex == got.displayIndex);
    TASK_CHECK(ref.deform.size() == got.deform.size());
    for (std::size_t i = 0; i < ref.deform.size(); ++i)
    {
        TASK_CHECK(std::fabs(ref.deform[i] - got.deform[i]) <= EPS);
    }
}

void assertSlotOrderEqual(Armature* ref, Armature* got)
{
    const auto& rs = ref->getSlots();
    const auto& gs = got->getSlots();
    TASK_CHECK(rs.size() == gs.size());
    for (std::size_t i = 0; i < rs.size(); ++i)
    {
        TASK_CHECK(rs[i]->getName() == gs[i]->getName());
        TASK_CHECK(rs[i]->_zOrder == gs[i]->_zOrder);
    }
}

void step(Armature* a, TestFactory& f, float seconds)
{
    a->advanceTime(seconds);
    f.runtime.advanceTime(0.0f);
}

TestFactory& factory()
{
    static TestFactory f;
    static bool parsed = false;
    if (!parsed)
    {
        TASK_CHECK(f.parseDragonBonesData(RIG_JSON));
        parsed = true;
    }
    return f;
}

} // namespace

// ===========================================================================
// continuation group
// ===========================================================================

// A state that has faded out and returned to the pool is brought back exactly,
// and the restored armature then matches an uninterrupted reference across loops.
TASK_CASE(continuation, fadeOutRemovalAndCrossLoop)
{
    auto& f = factory();
    auto ref = f.buildArmature("rig");
    auto test = f.buildArmature("rig");

    ref->getAnimation()->play("move", 0);
    test->getAnimation()->play("move", 0);
    const float prefix[] = {0.25f, 0.5f, 0.25f};
    for (const auto t : prefix) { step(ref, f, t); step(test, f, t); }

    const auto cp = AnimationCheckpoint::capture(*test);
    TASK_CHECK(cp != nullptr);
    assertPoseEqual(capturePose(ref), capturePose(test));

    // Diverge: a same-layer animation fades the original one out until it is pooled.
    test->getAnimation()->fadeIn("idle", 0.25f, 0, 0);
    step(test, f, 1.0f);
    step(test, f, 0.25f); // removal of a fully faded state happens on the next tick
    TASK_CHECK(test->getAnimation()->getState("move") == nullptr);

    TASK_CHECK(cp->restore(*test));
    TASK_CHECK(test->getAnimation()->getState("move") != nullptr);
    assertPoseEqual(capturePose(ref), capturePose(test));

    // advanceTime(0) must leave the published pose untouched.
    test->advanceTime(0.0f);
    assertPoseEqual(capturePose(ref), capturePose(test));

    // Identical control sequence afterwards, crossing several loop boundaries.
    const float suffix[] = {0.25f, 0.5f, 0.75f, 1.0f, 0.3f, 0.9f, 1.0f};
    for (const auto t : suffix)
    {
        step(ref, f, t);
        step(test, f, t);
        assertPoseEqual(capturePose(ref), capturePose(test));
        assertSlotOrderEqual(ref, test);
    }

    ref->dispose();
    test->dispose();
    f.runtime.advanceTime(0.0f);
}

// Two checkpoints captured at different moments can be restored repeatedly and
// in arbitrary order, each landing on its own reference scene.
TASK_CASE(continuation, twoCheckpointsOutOfOrder)
{
    auto& f = factory();
    auto ref = f.buildArmature("rig");
    auto test = f.buildArmature("rig");
    ref->getAnimation()->play("move", 0);
    test->getAnimation()->play("move", 0);

    step(ref, f, 0.25f); step(test, f, 0.25f);
    const auto cp1 = AnimationCheckpoint::capture(*test);
    const auto pose1 = capturePose(ref);
    step(ref, f, 0.5f); step(test, f, 0.5f);
    const auto cp2 = AnimationCheckpoint::capture(*test);
    const auto pose2 = capturePose(ref);
    TASK_CHECK(cp1 && cp2);

    // Random control noise in between, including an animation reset/swap.
    test->getAnimation()->reset();
    test->getAnimation()->play("idle", 0);
    step(test, f, 1.5f);

    TASK_CHECK(cp2->restore(*test));
    assertPoseEqual(pose2, capturePose(test));
    TASK_CHECK(cp1->restore(*test));
    assertPoseEqual(pose1, capturePose(test));
    TASK_CHECK(cp1->restore(*test)); // repeatable
    assertPoseEqual(pose1, capturePose(test));
    TASK_CHECK(cp2->restore(*test));
    assertPoseEqual(pose2, capturePose(test));

    // Both checkpoints remain independently usable.
    TASK_CHECK(cp1->restore(*test));
    TASK_CHECK(test->getAnimation()->getState("move") != nullptr);

    ref->dispose();
    test->dispose();
    f.runtime.advanceTime(0.0f);
}

// Bone mask, paused playhead and reverse playback survive capture/restore and
// keep producing the same scene as the reference on continuation.
TASK_CASE(continuation, boneMaskPauseAndReverse)
{
    auto& f = factory();
    auto ref = f.buildArmature("rig");
    auto test = f.buildArmature("rig");
    auto setup = [](Armature* a) {
        const auto st = a->getAnimation()->play("move", 0);
        st->addBoneMask("root", true);
        st->timeScale = -1.0f; // reverse
        a->getAnimation()->timeScale = 1.5f; // global multiplier
        a->setFlipX(true);
        a->getBone("root")->offset.y = 0.75f;
        a->getBone("root")->invalidUpdate();
        a->getSlot("img")->displayController = "move";
    };
    setup(ref);
    setup(test);

    step(ref, f, 0.25f); step(test, f, 0.25f);
    step(ref, f, 0.5f); step(test, f, 0.5f);
    ref->getAnimation()->stop("move");
    test->getAnimation()->stop("move");
    step(ref, f, 0.5f); step(test, f, 0.5f); // frozen while paused

    const auto cp = AnimationCheckpoint::capture(*test);
    TASK_CHECK(cp);
    assertPoseEqual(capturePose(ref), capturePose(test));

    test->getAnimation()->play("move", 0);
    step(test, f, 1.0f);
    TASK_CHECK(cp->restore(*test));
    assertPoseEqual(capturePose(ref), capturePose(test));
    TASK_CHECK(test->getFlipX() == true);
    TASK_CHECK(test->getAnimation()->timeScale == 1.5f);
    TASK_CHECK(test->getSlot("img")->displayController == "move");
    TASK_CHECK(std::fabs(test->getBone("root")->offset.y - 0.75f) < 2e-4f);

    test->advanceTime(0.0f);
    assertPoseEqual(capturePose(ref), capturePose(test));

    const float suffix[] = {0.25f, 0.5f, 0.75f};
    for (const auto t : suffix)
    {
        step(ref, f, t);
        step(test, f, t);
        assertPoseEqual(capturePose(ref), capturePose(test));
    }

    ref->dispose();
    test->dispose();
    f.runtime.advanceTime(0.0f);
}

// Display switching, color tween, sparse FFD and zOrder all track the reference.
TASK_CASE(continuation, displayColorSparseFfdAndZOrder)
{
    auto& f = factory();
    auto ref = f.buildArmature("rig");
    auto test = f.buildArmature("rig");
    ref->getAnimation()->play("move", 0);
    test->getAnimation()->play("move", 0);

    step(ref, f, 0.25f); step(test, f, 0.25f);
    step(ref, f, 0.25f); step(test, f, 0.25f); // display/color/zOrder frame boundary
    const auto cp = AnimationCheckpoint::capture(*test);
    TASK_CHECK(cp);
    assertPoseEqual(capturePose(ref), capturePose(test));
    assertSlotOrderEqual(ref, test);

    test->getAnimation()->reset();
    test->getAnimation()->play("idle", 0);
    step(test, f, 1.25f);
    TASK_CHECK(cp->restore(*test));
    assertPoseEqual(capturePose(ref), capturePose(test));
    assertSlotOrderEqual(ref, test);

    // Continue through the second display/color/ffd/zOrder key frame.
    const float suffix[] = {0.25f, 0.5f, 0.75f, 1.0f};
    for (const auto t : suffix)
    {
        step(ref, f, t);
        step(test, f, t);
        assertPoseEqual(capturePose(ref), capturePose(test));
        assertSlotOrderEqual(ref, test);
    }
    // Sparse FFD: the frame only drives vertex pair index 2 (offset 4).
    const auto mesh = static_cast<headless::CpuSlot*>(test->getSlot("meshSlot"));
    TASK_CHECK(mesh->_deformVertices != nullptr);
    TASK_CHECK(mesh->_deformVertices->vertices.size() == 8);

    ref->dispose();
    test->dispose();
    f.runtime.advanceTime(0.0f);
}

// A finite animation restored before completion still completes exactly once,
// with the same loop/complete scene as the uninterrupted reference.
TASK_CASE(continuation, finiteLoopCompletion)
{
    auto& f = factory();
    auto ref = f.buildArmature("rig");
    auto test = f.buildArmature("rig");
    ref->getAnimation()->play("finite", 2);
    test->getAnimation()->play("finite", 2);

    step(ref, f, 0.5f); step(test, f, 0.5f);
    const auto cp = AnimationCheckpoint::capture(*test);
    TASK_CHECK(cp);

    // Drive the test armature all the way to completion, then rewind.
    step(test, f, 6.0f);
    TASK_CHECK(test->getAnimation()->isCompleted());
    TASK_CHECK(cp->restore(*test));
    TASK_CHECK(!test->getAnimation()->isCompleted());
    assertPoseEqual(capturePose(ref), capturePose(test));

    // Identical suffix: both finish at the same relative moment, once.
    const float suffix[] = {0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    for (const auto t : suffix)
    {
        step(ref, f, t);
        step(test, f, t);
        assertPoseEqual(capturePose(ref), capturePose(test));
    }
    TASK_CHECK(ref->getAnimation()->isCompleted());
    TASK_CHECK(test->getAnimation()->isCompleted());
    TASK_CHECK(test->getAnimation()->getState("finite")->getCurrentPlayTimes() ==
               ref->getAnimation()->getState("finite")->getCurrentPlayTimes());

    ref->dispose();
    test->dispose();
    f.runtime.advanceTime(0.0f);
}

// ===========================================================================
// events group
// ===========================================================================

// Events already buffered for the next DragonBones::advanceTime() are restored
// with the same content and order, relinked to the rebuilt AnimationState.
TASK_CASE(events, queuedEventsRewoundAndRelinked)
{
    auto& f = factory();
    auto ref = f.buildArmature("rig");
    auto test = f.buildArmature("rig");
    auto rp = static_cast<RecProxy*>(ref->getProxy());
    auto tp = static_cast<RecProxy*>(test->getProxy());

    ref->getAnimation()->play("move", 0);
    test->getAnimation()->play("move", 0);
    // Reach the first frame event but do not dispatch: identical queued blocks
    // (startup + frameEvent:ping) for both armatures sit in the shared runtime.
    ref->advanceTime(0.25f); test->advanceTime(0.25f);
    ref->advanceTime(0.25f); test->advanceTime(0.25f);

    const auto cp = AnimationCheckpoint::capture(*test);
    TASK_CHECK(cp);
    TASK_CHECK(rp->records.empty() && tp->records.empty());

    // One shared runtime flush delivers both armatures' identical queued blocks.
    f.runtime.advanceTime(0.0f);
    const std::vector<std::string> referenceQueued = rp->records;
    TASK_CHECK(!referenceQueued.empty());
    bool sawPing = false;
    for (const auto& record : referenceQueued)
    {
        if (record == "frameEvent|ping|move") sawPing = true;
    }
    TASK_CHECK(sawPing);
    TASK_CHECK(tp->records == rp->records);

    // Diverge the test armature and flush: only it receives extra events.
    test->advanceTime(2.0f);
    f.runtime.advanceTime(0.0f);
    const auto divergentCount = tp->records.size();
    TASK_CHECK(divergentCount > referenceQueued.size());
    TASK_CHECK(rp->records.size() == referenceQueued.size());

    // Rewind: post-capture events are dropped, the captured queued block returns.
    // The reference armature has no pending events, so the shared queue now holds
    // only the test armature's restored block.
    TASK_CHECK(cp->restore(*test));
    f.runtime.advanceTime(0.0f);
    // Restored tail equals the reference's original queued block exactly.
    TASK_CHECK(tp->records.size() == divergentCount + referenceQueued.size());
    for (std::size_t i = 0; i < referenceQueued.size(); ++i)
    {
        TASK_CHECK(tp->records[divergentCount + i] == referenceQueued[i]);
    }
    TASK_CHECK(test->getAnimation()->getState("move") != nullptr);

    // Identical suffix afterwards produces identical callback sequences.
    rp->records.clear();
    tp->records.clear();
    const float suffix[] = {0.25f, 0.5f, 0.75f, 1.0f, 1.0f};
    for (const auto t : suffix)
    {
        ref->advanceTime(t); test->advanceTime(t);
        f.runtime.advanceTime(0.0f);
    }
    TASK_CHECK(rp->records.size() == tp->records.size());
    for (std::size_t i = 0; i < rp->records.size(); ++i)
    {
        TASK_CHECK(rp->records[i] == tp->records[i]);
    }

    ref->dispose();
    test->dispose();
    f.runtime.advanceTime(0.0f);
}

// Already delivered events are never re-emitted after a restore, and the
// post-restore callback sequence is identical to the reference's.
TASK_CASE(events, dispatchedEventsNotReemitted)
{
    auto& f = factory();
    auto ref = f.buildArmature("rig");
    auto test = f.buildArmature("rig");
    auto rp = static_cast<RecProxy*>(ref->getProxy());
    auto tp = static_cast<RecProxy*>(test->getProxy());

    ref->getAnimation()->play("move", 0);
    test->getAnimation()->play("move", 0);
    // Prefix fully dispatched: ping has already been delivered on both.
    step(ref, f, 0.5f);
    step(test, f, 0.5f);
    const auto prefixRecords = rp->records;
    TASK_CHECK(!prefixRecords.empty());

    const auto cp = AnimationCheckpoint::capture(*test);
    TASK_CHECK(cp);

    step(test, f, 2.0f); // divergent events delivered
    TASK_CHECK(cp->restore(*test));

    // Rebase the test log onto the reference prefix, then compare suffix output.
    tp->records = prefixRecords;
    const float suffix[] = {0.5f, 0.5f, 0.5f, 0.5f};
    for (const auto t : suffix)
    {
        step(ref, f, t);
        step(test, f, t);
    }
    TASK_CHECK(rp->records.size() == tp->records.size());
    for (std::size_t i = 0; i < rp->records.size(); ++i)
    {
        TASK_CHECK(rp->records[i] == tp->records[i]);
    }
    // No duplicated ping at the head of the test sequence.
    std::size_t pingCount = 0;
    for (const auto& r : tp->records)
    {
        if (r.find("frameEvent|ping") != std::string::npos) ++pingCount;
    }
    std::size_t refPing = 0;
    for (const auto& r : rp->records)
    {
        if (r.find("frameEvent|ping") != std::string::npos) ++refPing;
    }
    TASK_CHECK(pingCount == refPing);

    ref->dispose();
    test->dispose();
    f.runtime.advanceTime(0.0f);
}

// ===========================================================================
// isolation group
// ===========================================================================

// Two armatures share one DragonBonesData with frame caching enabled: restoring
// one forces only that instance onto an uncached path; the sibling keeps using
// the shared cache and shared frames are never corrupted.
TASK_CASE(isolation, sharedAssetCacheDoesNotLeak)
{
    auto& f = factory();
    auto restored = f.buildArmature("rig");
    auto sibling = f.buildArmature("rig");
    restored->setCacheFrameRate(4);
    sibling->setCacheFrameRate(4);

    restored->getAnimation()->play("move", 0);
    sibling->getAnimation()->play("move", 0);
    step(restored, f, 0.25f); step(sibling, f, 0.25f);
    step(restored, f, 0.25f); step(sibling, f, 0.25f);

    const auto cp = AnimationCheckpoint::capture(*restored);
    TASK_CHECK(cp);
    const auto sharedData = restored->getArmatureData();

    restored->getAnimation()->reset();
    restored->getAnimation()->play("move", 0);
    step(restored, f, 1.0f);
    TASK_CHECK(cp->restore(*restored));
    restored->advanceTime(0.0f); // zero-step stability on the uncached path

    // Let the sibling run its full normal cached path first; it may append shared
    // cache frames, that is its legitimate business.
    const auto before = sibling->getBone("root")->globalTransformMatrix.tx;
    step(sibling, f, 0.25f);
    const auto after = sibling->getBone("root")->globalTransformMatrix.tx;
    TASK_CHECK(after != before || after == 0.0f); // animation still advancing/valid

    // From here the shared cache must stop growing: every further frame is produced
    // by the restored instance on its private uncached path, never touching it.
    const auto cachedFramesAfterSibling = sharedData->parent->cachedFrames.size();
    const auto r0 = restored->getBone("root")->globalTransformMatrix.tx;
    step(restored, f, 1.0f);
    step(restored, f, 1.0f);
    const auto r1 = restored->getBone("root")->globalTransformMatrix.tx;
    TASK_CHECK(std::fabs(r1 - r0) < 2e-4f); // same loop position one period later
    TASK_CHECK(sharedData->parent->cachedFrames.size() == cachedFramesAfterSibling);

    // And its cachedFrameIndices must never mask the restored pose: the instance
    // keeps evaluating frame-by-frame (armature cache index stays invalidated).
    restored->advanceTime(0.25f);
    TASK_CHECK(restored->_cacheFrameIndex == -1);

    restored->dispose();
    sibling->dispose();
    f.runtime.advanceTime(0.0f);
}

// Wrong instance, stale generation after pool reuse at the same address, and
// failed restores leave the live scene completely untouched and playable.
TASK_CASE(isolation, wrongInstanceStaleGenerationAndFailureAtomic)
{
    auto& f = factory();
    auto owner = f.buildArmature("rig");
    auto other = f.buildArmature("rig");
    owner->getAnimation()->play("move", 0);
    other->getAnimation()->play("idle", 0);
    step(owner, f, 0.5f);
    step(other, f, 0.5f);

    const auto cp = AnimationCheckpoint::capture(*owner);
    TASK_CHECK(cp);
    const auto otherState = other->getAnimation()->getState("idle");
    const auto otherTime = otherState->getCurrentTime();

    // Wrong armature: rejected and the other armature keeps its own scene.
    TASK_CHECK(!cp->restore(*other));
    TASK_CHECK(other->getAnimation()->getState("idle") == otherState);
    TASK_CHECK(otherState->getCurrentTime() == otherTime);

    // Pool reuse at the same address: the generation token invalidates the cp.
    const auto address = static_cast<void*>(owner);
    owner->dispose();
    f.runtime.advanceTime(0.0f);
    const auto reborn = f.buildArmature("rig");
    TASK_CHECK(static_cast<void*>(reborn) == address); // pool handed back same storage
    TASK_CHECK(!cp->restore(*reborn));

    // The reborn armature is fully functional after the rejected restore.
    reborn->getAnimation()->play("move", 0);
    const auto x0 = reborn->getBone("root")->globalTransformMatrix.tx;
    step(reborn, f, 0.5f);
    const auto x1 = reborn->getBone("root")->globalTransformMatrix.tx;
    TASK_CHECK(x1 != x0);

    other->dispose();
    reborn->dispose();
    f.runtime.advanceTime(0.0f);
}

// Scenes outside the support scope are refused instead of half-captured.
TASK_CASE(isolation, unsupportedScenesRejected)
{
    // IK constraint.
    headless::Factory ikFactory;
    TASK_CHECK(ikFactory.parseDragonBonesData(R"JSON(
{"version":"5.5","compatibleVersion":"5.5","name":"cpik","frameRate":4,
 "armature":[{"name":"rig","type":"Armature",
  "bone":[{"name":"root"},{"name":"tip","parent":"root"}],
  "ik":[{"name":"c","bone":"tip","target":"root"}],
  "slot":[{"name":"s","parent":"root","displayIndex":0}],
  "skin":[{"name":"default","slot":[{"name":"s","display":[{"name":"i","type":"image"}]}]}],
  "animation":[{"name":"move","duration":4,"playTimes":0}]}]}
)JSON"));
    auto ik = ikFactory.buildArmature("rig");
    ik->getAnimation()->play("move", 0);
    TASK_CHECK(AnimationCheckpoint::capture(*ik) == nullptr);
    ik->dispose();
    ikFactory.runtime.advanceTime(0.0f);

    // Frame Play action.
    headless::Factory playFactory;
    TASK_CHECK(playFactory.parseDragonBonesData(R"JSON(
{"version":"5.5","compatibleVersion":"5.5","name":"cpplay","frameRate":4,
 "armature":[{"name":"rig","type":"Armature",
  "bone":[{"name":"root"}],
  "slot":[{"name":"s","parent":"root","displayIndex":0}],
  "skin":[{"name":"default","slot":[{"name":"s","display":[{"name":"i","type":"image"}]}]}],
  "animation":[{"name":"move","duration":4,"playTimes":0,
   "frame":[{"duration":2,"action":"other"},{"duration":2}]}]}]}
)JSON"));
    auto pa = playFactory.buildArmature("rig");
    // Do not play first: playing a 0-fadeIn animation synchronously runs its frame-0
    // Play action through advanceTime(0). The support check reads the parsed action
    // data directly, so capture on the fresh armature already refuses the scene.
    TASK_CHECK(AnimationCheckpoint::capture(*pa) == nullptr);
    pa->dispose();
    playFactory.runtime.advanceTime(0.0f);

    // Child armature display.
    headless::Factory childFactory;
    TASK_CHECK(childFactory.parseDragonBonesData(R"JSON(
{"version":"5.5","compatibleVersion":"5.5","name":"cpchild","frameRate":4,
 "armature":[
  {"name":"rig","type":"Armature","bone":[{"name":"root"}],
   "slot":[{"name":"s","parent":"root","displayIndex":0}],
   "skin":[{"name":"default","slot":[{"name":"s","display":[{"name":"kid","type":"armature"}]}]}],
   "animation":[{"name":"move","duration":4,"playTimes":0}]},
  {"name":"kid","type":"Armature","bone":[{"name":"root"}],
   "slot":[{"name":"s","parent":"root","displayIndex":0}],
   "skin":[{"name":"default","slot":[{"name":"s","display":[{"name":"i","type":"image"}]}]}],
   "animation":[]}]}
)JSON"));
    auto ca = childFactory.buildArmature("rig");
    ca->getAnimation()->play("move", 0);
    TASK_CHECK(AnimationCheckpoint::capture(*ca) == nullptr);
    ca->dispose();
    childFactory.runtime.advanceTime(0.0f);
}

// capture()/restore() invoked from inside an event callback must be refused.
TASK_CASE(isolation, reentrantCallsFromCallbackRejected)
{
    struct GuardProxy : RecProxy
    {
        Armature* target = nullptr;
        std::shared_ptr<const AnimationCheckpoint> held;
        bool captureRejected = false;
        bool restoreRejected = false;
        void dispatchDBEvent(const std::string& type, EventObject* e) override
        {
            RecProxy::dispatchDBEvent(type, e);
            if (target == nullptr) return;
            captureRejected = captureRejected || (AnimationCheckpoint::capture(*target) == nullptr);
            if (held)
            {
                restoreRejected = restoreRejected || (!held->restore(*target));
            }
        }
    };
    struct GuardFactory : headless::Factory
    {
        mutable GuardProxy* guard = nullptr;
        Armature* _buildArmature(const BuildArmaturePackage& p) const override
        {
            const auto a = BaseObject::borrowObject<Armature>();
            guard = new GuardProxy();
            proxies.push_back(guard);
            a->init(p.armature, guard, guard, _dragonBones);
            return a;
        }
    };

    GuardFactory gf;
    TASK_CHECK(gf.parseDragonBonesData(RIG_JSON));
    auto a = gf.buildArmature("rig");
    gf.guard->target = a;
    a->getAnimation()->play("move", 0);
    a->advanceTime(0.5f);
    gf.guard->held = AnimationCheckpoint::capture(*a);
    TASK_CHECK(gf.guard->held != nullptr);
    gf.runtime.advanceTime(0.0f); // runs the callbacks
    TASK_CHECK(gf.guard->captureRejected);
    TASK_CHECK(gf.guard->restoreRejected);

    a->dispose();
    gf.runtime.advanceTime(0.0f);
}
