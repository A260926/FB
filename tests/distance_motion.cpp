#include "task_support/check.h"
#include "checks/fixture.h"
#include "animation/CrossFadeController.h"
#include <cmath>
#include <vector>

namespace {
	const float kEps = 2e-5f;
	const double kPi = 3.14159265358979323846;

	bool Near(float a, float b, float eps = kEps) {
		return std::fabs(a - b) <= eps;
	}
	bool NearD(double a, double b, double eps = 2e-5) {
		return std::fabs(a - b) <= eps;
	}
	Transform YawWorld(float x, float y, float z, float angle) {
		return Transform(vec3(x, y, z),
			angleAxis(angle, vec3(0, 1, 0)), vec3(1, 1, 1));
	}
	// A clip whose root never travels in XZ: arc length is zero.
	Clip MakeZeroPathClip() {
		Clip clip;
		auto& t = clip[0];
		auto& p = t.GetPositionTrack();
		auto& q = t.GetRotationTrack();
		p.Resize(3);
		q.Resize(3);
		const float ys[] = { 0.0f, 0.2f, 0.0f };
		for (unsigned i = 0; i < 3; ++i) {
			p[i] = {};
			q[i] = {};
			p[i].mTime = q[i].mTime = float(i);
			p[i].mValue[0] = 10.0f;
			p[i].mValue[1] = ys[i];
			p[i].mValue[2] = 3.0f;
			quat r = angleAxis(float(i) * 0.5f, vec3(0, 1, 0));
			q[i].mValue[0] = r.x;
			q[i].mValue[1] = r.y;
			q[i].mValue[2] = r.z;
			q[i].mValue[3] = r.w;
		}
		clip.RecalculateDuration();
		return clip;
	}
}

// ---------------- distance group -----------------------------------------

static int distance_arc_length_and_keys(void) {
	Skeleton skeleton = makeSkeleton();
	Clip clip = makeClip();
	CrossFadeController ctrl(skeleton);
	TASK_CHECK(ctrl.PlayDistance(&clip, 0, Transform()));

	// XZ path: 1 (walk) + 0 (pause plateau) + 2 (turn) = 3, while the
	// start-to-end chord is only sqrt(5).
	const double L = 3.0;
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 2.0)); // nonzero source start
	TASK_CHECK(ctrl.AdvanceDistance(0.5));
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 2.5));
	TASK_CHECK(ctrl.AdvanceDistance(0.5)); // d = 1, start of the plateau
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 3.0)); // earliest key, never 4
	// A zero-length ds consumes nothing and changes nothing.
	double frozenTime = ctrl.GetSourceTime();
	TASK_CHECK(ctrl.AdvanceDistance(0.0));
	TASK_CHECK(NearD(ctrl.GetSourceTime(), frozenTime));
	TASK_CHECK(ctrl.AdvanceDistance(0.5)); // r = 1.5 -> u = 4.25
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 4.25));
	TASK_CHECK(NearD(L, 3.0) && NearD(std::sqrt(5.0), 2.2360679));
	return 0;
}

static int distance_loops_reverse_and_world(void) {
	Skeleton skeleton = makeSkeleton();
	Clip clip = makeClip();

	CrossFadeController one(skeleton);
	TASK_CHECK(one.PlayDistance(&clip, 0, Transform()));
	CrossFadeController stepped(skeleton);
	TASK_CHECK(stepped.PlayDistance(&clip, 0, Transform()));

	// One exact loop lands back on the cycle start in source time, and the
	// world root receives the full-cycle rigid body C (hand computed:
	// R(-30deg) applied to the chord (1, 2), yaw 90deg).
	TASK_CHECK(one.AdvanceDistance(3.0));
	TASK_CHECK(NearD(one.GetSourceTime(), 2.0));
	Transform w = one.GetRootWorld();
	TASK_CHECK(NearD(w.position.x, 1.8660254));
	TASK_CHECK(NearD(w.position.z, 1.2320508));
	TASK_CHECK(NearD(w.position.y, 0.0));
	double yaw = 2.0 * std::atan2((double)w.rotation.y, (double)w.rotation.w);
	TASK_CHECK(NearD(yaw, kPi / 2.0));

	// One big step crossing two loops must equal seven unit steps.
	CrossFadeController big(skeleton);
	TASK_CHECK(big.PlayDistance(&clip, 0, Transform()));
	TASK_CHECK(big.AdvanceDistance(7.0));
	for (int i = 0; i < 7; ++i) {
		TASK_CHECK(stepped.AdvanceDistance(1.0));
	}
	TASK_CHECK(NearD(big.GetSourceTime(), stepped.GetSourceTime()));
	TASK_CHECK(NearD(big.GetSourceTime(), 3.0)); // 7 = 2*3 + 1
	// World yaw = C^2 (180deg of turning) plus Q(u=3) (30deg into the
	// cycle) = 210deg, wrapped onto (-180, 180] as -150deg.
	double yaw7 = 2.0 * std::atan2(
		(double)big.GetRootWorld().rotation.y,
		(double)big.GetRootWorld().rotation.w);
	TASK_CHECK(NearD(yaw7, -5.0 * kPi / 6.0));
	Transform wb = big.GetRootWorld();
	Transform ws = stepped.GetRootWorld();
	TASK_CHECK(Near(wb.position.x, ws.position.x));
	TASK_CHECK(Near(wb.position.z, ws.position.z));
	TASK_CHECK(Near(wb.rotation.y, ws.rotation.y));
	TASK_CHECK(Near(wb.rotation.w, ws.rotation.w));

	// Negative distances split the same way: -3 is one full loop back.
	CrossFadeController back(skeleton);
	TASK_CHECK(back.PlayDistance(&clip, 0, Transform()));
	TASK_CHECK(back.AdvanceDistance(-3.0));
	TASK_CHECK(NearD(back.GetSourceTime(), 2.0));
	TASK_CHECK(back.AdvanceDistance(-1.0)); // d = -4: k = -2, r = 2 -> 4.5
	TASK_CHECK(NearD(back.GetSourceTime(), 4.5));
	// Reaching d = 3 by a negative detour gives the identical source time
	// and world root as arriving there forward.
	TASK_CHECK(back.AdvanceDistance(7.0));
	TASK_CHECK(NearD(back.GetSourceTime(), 2.0));
	Transform wa = back.GetRootWorld();
	TASK_CHECK(Near(wa.position.x, w.position.x));
	TASK_CHECK(Near(wa.position.z, w.position.z));
	return 0;
}

static int distance_bounce_kept_and_root_stripped(void) {
	Skeleton skeleton = makeSkeleton();
	Clip clip = makeClip();
	CrossFadeController ctrl(skeleton);
	TASK_CHECK(ctrl.PlayDistance(&clip, 0, Transform()));
	TASK_CHECK(ctrl.AdvanceDistance(0.5)); // u = 2.5

	// At u = 2.5 the source root is (10.5, .1, 3) yaw ~37.5deg. After
	// removing G(u) the root keeps only its vertical bounce, with identity
	// rotation; the other joints keep their ordinary sampled values.
	Transform root = ctrl.GetCurrentPose().GetLocalTransform(0);
	TASK_CHECK(Near(root.position.x, 0.0f));
	TASK_CHECK(Near(root.position.z, 0.0f));
	TASK_CHECK(Near(root.position.y, 0.1f));
	TASK_CHECK(Near(root.rotation.x, 0.0f));
	TASK_CHECK(Near(root.rotation.y, 0.0f));
	TASK_CHECK(Near(root.rotation.z, 0.0f));
	TASK_CHECK(Near(root.rotation.w, 1.0f));
	// Hand track at t = 2.5: x goes 1 -> 2 over [2, 5].
	Transform hand = ctrl.GetCurrentPose().GetLocalTransform(2);
	TASK_CHECK(Near(hand.position.x, 1.0f + 0.5f / 3.0f));
	return 0;
}

static int distance_missing_rotation_uses_static(void) {
	Skeleton skeleton = makeSkeleton();

	// No root rotation track: the rest pose root carries a fixed yaw, which
	// must act as the static root rotation while the XZ path still drives.
	Pose rest = skeleton.GetRestPose();
	rest.SetLocalTransform(0,
		Transform(vec3(0, 0, 0), angleAxis(kPi / 2.0f, vec3(0, 1, 0)),
			vec3(1, 1, 1)));
	Skeleton turned(rest, rest, {"root", "hip", "hand"});

	Clip clip;
	auto& p = clip[0].GetPositionTrack();
	p.Resize(3);
	const vec3 keys[] = { vec3(0, 0, 0), vec3(1, 0, 0), vec3(1, 0, 1) };
	for (unsigned i = 0; i < 3; ++i) {
		p[i] = {};
		p[i].mTime = float(i);
		p[i].mValue[0] = keys[i].x;
		p[i].mValue[1] = keys[i].y;
		p[i].mValue[2] = keys[i].z;
	}
	clip.RecalculateDuration();

	CrossFadeController ctrl(turned);
	TASK_CHECK(ctrl.PlayDistance(&clip, 0, Transform()));
	TASK_CHECK(ctrl.AdvanceDistance(1.0)); // first segment, length 1
	// The static 90deg yaw is part of G(a) and is stripped into Q, so only
	// the path direction changes the world: +X in clip space maps to -Z.
	Transform w = ctrl.GetRootWorld();
	double yaw = 2.0 * std::atan2((double)w.rotation.y, (double)w.rotation.w);
	TASK_CHECK(NearD(yaw, 0.0));
	TASK_CHECK(Near(w.position.x, 0.0f));
	TASK_CHECK(Near(w.position.z, -1.0f));
	// The de-rooted root keeps the bounce (none here) and identity rotation.
	Transform root = ctrl.GetCurrentPose().GetLocalTransform(0);
	TASK_CHECK(Near(root.rotation.y, 0.0f) && Near(root.rotation.w, 1.0f));
	return 0;
}

static int distance_large_loop_count_and_update_guard(void) {
	Skeleton skeleton = makeSkeleton();
	Clip clip = makeClip();

	// Queries up to 10000 loops must remain finite and keep their phase;
	// 9999 full loops plus one unit lands on r = 1 (u = 3).
	CrossFadeController far(skeleton);
	TASK_CHECK(far.PlayDistance(&clip, 0, Transform()));
	double bigDistance = 9999.0 * 3.0 + 1.0;
	TASK_CHECK(far.AdvanceDistance(bigDistance));
	TASK_CHECK(std::isfinite(far.GetRootWorld().position.x));
	TASK_CHECK(std::isfinite(far.GetRootWorld().position.z));
	TASK_CHECK(NearD(far.GetSourceTime(), 3.0));
	// A negative jump of the same magnitude returns exactly to the start.
	TASK_CHECK(far.AdvanceDistance(-bigDistance));
	TASK_CHECK(NearD(far.GetSourceTime(), 2.0));
	TASK_CHECK(Near(far.GetRootWorld().position.x, 0.0f));
	TASK_CHECK(Near(far.GetRootWorld().position.z, 0.0f));

	// Exactly 10000 loops is supported; one more unit past it is rejected
	// and leaves the controller at the boundary.
	CrossFadeController limit(skeleton);
	TASK_CHECK(limit.PlayDistance(&clip, 0, Transform()));
	TASK_CHECK(limit.AdvanceDistance(10000.0 * 3.0));
	TASK_CHECK(NearD(limit.GetSourceTime(), 2.0)); // r = 0 -> a
	double atLimitTime = limit.GetSourceTime();
	TASK_CHECK(!limit.AdvanceDistance(1.0));
	TASK_CHECK(NearD(limit.GetSourceTime(), atLimitTime));

	// Update() must never advance distance mode.
	CrossFadeController guarded(skeleton);
	TASK_CHECK(guarded.PlayDistance(&clip, 0, Transform()));
	TASK_CHECK(guarded.AdvanceDistance(1.0));
	double timeBefore = guarded.GetSourceTime();
	Transform worldBefore = guarded.GetRootWorld();
	guarded.Update(10.0f);
	TASK_CHECK(NearD(guarded.GetSourceTime(), timeBefore));
	TASK_CHECK(Near(guarded.GetRootWorld().position.x,
		worldBefore.position.x));
	TASK_CHECK(Near(guarded.GetRootWorld().position.z,
		worldBefore.position.z));

	// Returning to the second-based path restores ordinary behavior.
	guarded.Play(&clip);
	guarded.Update(0.5f);
	TASK_CHECK(Near(guarded.GetCurrentPose().GetLocalTransform(0).position.x,
		10.5f));
	// And the distance path can be re-entered afterwards.
	TASK_CHECK(guarded.PlayDistance(&clip, 0, Transform()));
	TASK_CHECK(NearD(guarded.GetSourceTime(), 2.0));
	return 0;
}

static int distance_controller_copy_isolation(void) {
	Skeleton skeleton = makeSkeleton();
	Clip clip = makeClip();
	CrossFadeController original(skeleton);
	TASK_CHECK(original.PlayDistance(&clip, 0, YawWorld(1, 0, 2, 0.25f)));
	TASK_CHECK(original.AdvanceDistance(2.0));

	// A copied controller drives the same shared Clip with its own state.
	CrossFadeController copy = original;
	TASK_CHECK(copy.AdvanceDistance(1.0));
	TASK_CHECK(NearD(original.GetSourceTime(), 4.5)); // untouched at d = 2
	TASK_CHECK(NearD(copy.GetSourceTime(), 2.0));     // copy at d = 3 = L
	// The copy moved one more unit, so its world root must differ.
	Transform wo = original.GetRootWorld();
	Transform wc = copy.GetRootWorld();
	TASK_CHECK(!(Near(wo.position.x, wc.position.x) &&
		Near(wo.position.z, wc.position.z)));
	TASK_CHECK(clip.GetLooping() == true);
	return 0;
}

// ---------------- handoff group ------------------------------------------
static int handoff_phase_match_and_progress(void) {
	Skeleton skeleton = makeSkeleton();
	Clip a = makeClip();       // L = 3
	Clip b = makeClip(2, 3);   // XZ doubled: L = 6
	CrossFadeController ctrl(skeleton);
	TASK_CHECK(ctrl.PlayDistance(&a, 0, Transform()));
	TASK_CHECK(ctrl.AdvanceDistance(1.0)); // phase r/L = 1/3

	Transform before = ctrl.GetRootWorld();
	TASK_CHECK(ctrl.FadeToDistance(&b, 100.0));
	Transform after = ctrl.GetRootWorld();
	TASK_CHECK(Near(before.position.x, after.position.x));
	TASK_CHECK(Near(before.position.z, after.position.z));
	// New clip starts on the same normalized phase: (1/3)*6 = 2, and r = 2
	// lands on the start of b's pause plateau, u = 3.
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 3.0));

	// Halfway through a short fade the de-rooted hand pose is an ordinary
	// Blend between the frozen pose and the new clip's de-rooted pose.
	CrossFadeController blend(skeleton);
	TASK_CHECK(blend.PlayDistance(&a, 0, Transform()));
	TASK_CHECK(blend.AdvanceDistance(1.0));       // A: r = 1, u = 3
	TASK_CHECK(blend.FadeToDistance(&b, 2.0));
	TASK_CHECK(blend.AdvanceDistance(1.0));       // weight 0.5, B r = 3
	float handX = blend.GetCurrentPose().GetLocalTransform(2).position.x;
	// Frozen A hand at u=3 is 4/3; B at r=3 (u=4.25) is 15/4; midpoint.
	TASK_CHECK(Near(handX, 61.0f / 24.0f));

	// Finish the fade: the controller now drives clip b alone.
	TASK_CHECK(blend.AdvanceDistance(1.0));
	TASK_CHECK(blend.GetcurrentClip() == &b);
	TASK_CHECK(blend.AdvanceDistance(1.0));
	TASK_CHECK(blend.GetcurrentClip() == &b);
	return 0;
}

static int handoff_interrupt_zero_and_same_clip(void) {
	Skeleton skeleton = makeSkeleton();
	Clip a = makeClip();
	Clip b = makeClip(2, 3);
	CrossFadeController ctrl(skeleton);
	TASK_CHECK(ctrl.PlayDistance(&a, 0, YawWorld(4, 0, -2, 0.3f)));
	TASK_CHECK(ctrl.AdvanceDistance(1.0));
	TASK_CHECK(ctrl.FadeToDistance(&b, 4.0));
	TASK_CHECK(ctrl.AdvanceDistance(2.0)); // weight 0.5, fade unfinished
	float blendedHand = ctrl.GetCurrentPose().GetLocalTransform(2).position.x;

	// Interrupting restarts from the already blended output, no queue.
	Transform worldBefore = ctrl.GetRootWorld();
	TASK_CHECK(ctrl.FadeToDistance(&a, 4.0)); // same clip also restarts
	TASK_CHECK(Near(ctrl.GetCurrentPose().GetLocalTransform(2).position.x,
		blendedHand));
	TASK_CHECK(Near(ctrl.GetRootWorld().position.x, worldBefore.position.x));
	// B had reached distance 4 of L = 6 (phase 2/3); A restarts at the
	// same phase, distance 2 of L = 3, which maps to u = 4.5.
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 4.5));

	// Zero fade distance swaps the pose immediately, world root still fixed.
	Transform worldNow = ctrl.GetRootWorld();
	TASK_CHECK(ctrl.FadeToDistance(&b, 0.0));
	TASK_CHECK(ctrl.GetcurrentClip() == &b);
	// A was at phase 2/3 again; B resumes at distance 4 (r = 4 -> u = 4.5).
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 4.5));
	TASK_CHECK(Near(ctrl.GetRootWorld().position.x, worldNow.position.x));
	TASK_CHECK(Near(ctrl.GetRootWorld().position.z, worldNow.position.z));
	return 0;
}

static int handoff_failure_recovery_and_isolation(void) {
	Skeleton skeleton = makeSkeleton();
	Clip a = makeClip();
	Clip zero = MakeZeroPathClip();
	CrossFadeController ctrl(skeleton);
	TASK_CHECK(ctrl.PlayDistance(&a, 0, Transform()));
	TASK_CHECK(ctrl.AdvanceDistance(1.5));
	double goodTime = ctrl.GetSourceTime();
	Transform goodWorld = ctrl.GetRootWorld();

	// Rejected calls leave time, world root and pose untouched.
	TASK_CHECK(!ctrl.FadeToDistance(&zero, 2.0));
	TASK_CHECK(!ctrl.FadeToDistance(&a, -1.0));
	TASK_CHECK(!ctrl.AdvanceDistance(std::nan("")));
	TASK_CHECK(NearD(ctrl.GetSourceTime(), goodTime));
	TASK_CHECK(Near(ctrl.GetRootWorld().position.x, goodWorld.position.x));
	TASK_CHECK(Near(ctrl.GetRootWorld().position.z, goodWorld.position.z));

	// The controller keeps working after the rejected calls.
	TASK_CHECK(ctrl.AdvanceDistance(0.5)); // d = 2 -> u = 4.5
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 4.5));

	// Two controllers sharing one Clip and Skeleton keep independent state.
	CrossFadeController other(skeleton);
	TASK_CHECK(other.PlayDistance(&a, 0, Transform()));
	TASK_CHECK(NearD(other.GetSourceTime(), 2.0));
	TASK_CHECK(other.AdvanceDistance(2.0)); // r = 2 -> u = 4.5
	TASK_CHECK(NearD(ctrl.GetSourceTime(), 4.5));
	TASK_CHECK(NearD(other.GetSourceTime(), 4.5));
	return 0;
}

static int handoff_rejected_call_keeps_unfinished_fade(void) {
	Skeleton skeleton = makeSkeleton();
	Clip a = makeClip();
	Clip b = makeClip(2, 3);
	Clip zero = MakeZeroPathClip();
	CrossFadeController ctrl(skeleton);
	TASK_CHECK(ctrl.PlayDistance(&a, 0, Transform()));
	TASK_CHECK(ctrl.AdvanceDistance(1.0));
	TASK_CHECK(ctrl.FadeToDistance(&b, 4.0));
	TASK_CHECK(ctrl.AdvanceDistance(1.0)); // weight 0.25, fade in progress
	float handDuring =
		ctrl.GetCurrentPose().GetLocalTransform(2).position.x;
	double timeDuring = ctrl.GetSourceTime();
	Transform worldDuring = ctrl.GetRootWorld();

	// Invalid calls must not disturb the unfinished transition.
	TASK_CHECK(!ctrl.FadeToDistance(&zero, 2.0));
	TASK_CHECK(!ctrl.FadeToDistance(&b, -1.0));
	TASK_CHECK(!ctrl.AdvanceDistance(std::nan("")));
	TASK_CHECK(Near(ctrl.GetCurrentPose().GetLocalTransform(2).position.x,
		handDuring));
	TASK_CHECK(NearD(ctrl.GetSourceTime(), timeDuring));
	TASK_CHECK(Near(ctrl.GetRootWorld().position.x,
		worldDuring.position.x));

	// The same transition then continues and completes normally.
	TASK_CHECK(ctrl.AdvanceDistance(3.0)); // traveled reaches the fade length
	TASK_CHECK(ctrl.GetcurrentClip() == &b);
	return 0;
}

// ---------------- palette group ------------------------------------------

static int palette_vertex_world_position(void) {
	Skeleton skeleton = makeSkeleton();
	Clip clip = makeClip();
	CrossFadeController ctrl(skeleton);
	// World root: translate (5, 0, 7) and yaw 90 degrees.
	TASK_CHECK(ctrl.PlayDistance(&clip, 0, YawWorld(5, 0, 7, kPi / 2.0f)));

	// At d = 0 the de-rooted root is identity (u = a = 2), so combining the
	// world root with the de-rooted pose gives the full world skeleton.
	Pose model = ctrl.GetCurrentPose();
	Transform worldRoot = ctrl.GetRootWorld();
	model.SetLocalTransform(0,
		combine(worldRoot, model.GetLocalTransform(0)));

	std::vector<mat4> palette;
	model.GetMatrixPalette(palette);
	std::vector<mat4>& invBind = skeleton.GetInvBindPose();
	TASK_CHECK(palette.size() == 3 && invBind.size() == 3);

	// Bind pose of the hand joint sits at (1, 1, 0), so this vertex is the
	// hand origin in bind space; after skinning it equals the current hand
	// global transform: R90 maps +X to -Z, giving (5, 1, 6).
	vec3 vertex(1, 1, 0);
	vec3 skinned = transformPoint(palette[2] * invBind[2], vertex);
	TASK_CHECK(Near(skinned.x, 5.0f));
	TASK_CHECK(Near(skinned.y, 1.0f));
	TASK_CHECK(Near(skinned.z, 6.0f));

	// The same result must come from the pose hierarchy directly, proving
	// the new output feeds the existing palette / inverse-bind pipeline.
	vec3 direct = transformPoint(model.GetGlobalTransform(2),
		transformPoint(invBind[2], vertex));
	TASK_CHECK(Near(skinned.x, direct.x));
	TASK_CHECK(Near(skinned.y, direct.y));
	TASK_CHECK(Near(skinned.z, direct.z));

	// Advance into a bounce frame: skinning still closes to hierarchy math.
	TASK_CHECK(ctrl.AdvanceDistance(0.5));
	model = ctrl.GetCurrentPose();
	worldRoot = ctrl.GetRootWorld();
	model.SetLocalTransform(0,
		combine(worldRoot, model.GetLocalTransform(0)));
	model.GetMatrixPalette(palette);
	vec3 skinned2 = transformPoint(palette[2] * invBind[2], vertex);
	vec3 direct2 = transformPoint(model.GetGlobalTransform(2),
		transformPoint(invBind[2], vertex));
	TASK_CHECK(Near(skinned2.x, direct2.x));
	TASK_CHECK(Near(skinned2.y, direct2.y));
	TASK_CHECK(Near(skinned2.z, direct2.z));
	return 0;
}

// ---------------- invalid group ------------------------------------------

static int invalid_play_arguments(void) {
	Skeleton skeleton = makeSkeleton();
	Clip clip = makeClip();
	CrossFadeController ctrl(skeleton);

	// Null clip and a joint that is not the parentless root.
	TASK_CHECK(!ctrl.PlayDistance(0, 0, Transform()));
	TASK_CHECK(!ctrl.PlayDistance(&clip, 1, Transform()));
	TASK_CHECK(!ctrl.PlayDistance(&clip, 99, Transform()));

	// Malformed world transforms.
	Transform tilted;
	tilted.rotation = angleAxis(1.0f, vec3(1, 0, 0));
	TASK_CHECK(!ctrl.PlayDistance(&clip, 0, tilted));
	Transform scaled(vec3(0, 0, 0), quat(), vec3(2, 1, 1));
	TASK_CHECK(!ctrl.PlayDistance(&clip, 0, scaled));
	Transform nanWorld;
	nanWorld.position.x = std::nan("");
	TASK_CHECK(!ctrl.PlayDistance(&clip, 0, nanWorld));
	return 0;
}

static int invalid_clips_and_source_preservation(void) {
	Skeleton skeleton = makeSkeleton();
	CrossFadeController ctrl(skeleton);

	// Non-looping clip is rejected; its looping flag must not be touched.
	Clip nonLoop = makeClip();
	nonLoop.SetLooping(false);
	TASK_CHECK(!ctrl.PlayDistance(&nonLoop, 0, Transform()));
	TASK_CHECK(nonLoop.GetLooping() == false);

	// Zero XZ path length.
	Clip zero = MakeZeroPathClip();
	TASK_CHECK(!ctrl.PlayDistance(&zero, 0, Transform()));

	// Root position track not Linear.
	Clip constant = makeClip();
	constant[0].GetPositionTrack().SetInterpolation(Interpolation::Constant);
	TASK_CHECK(!ctrl.PlayDistance(&constant, 0, Transform()));

	// Only one root position key.
	Clip oneKey;
	oneKey[0].GetPositionTrack().Resize(1);
	oneKey.RecalculateDuration();
	TASK_CHECK(!ctrl.PlayDistance(&oneKey, 0, Transform()));

	// Root rotation leaves the Y axis.
	Clip tiltedRot = makeClip();
	tiltedRot[0].GetRotationTrack()[0].mValue[0] = 0.5f;
	tiltedRot[0].GetRotationTrack()[0].mValue[3] = 0.8660254f;
	TASK_CHECK(!ctrl.PlayDistance(&tiltedRot, 0, Transform()));

	// A legal clip still plays after every rejection.
	Clip good = makeClip();
	TASK_CHECK(ctrl.PlayDistance(&good, 0, Transform()));
	TASK_CHECK(ctrl.AdvanceDistance(1.0));

	// Shared source data is unchanged after all that sampling and switching.
	TASK_CHECK(good.GetLooping() == true);
	Pose sampled = skeleton.GetRestPose();
	TASK_CHECK(Near(good.Sample(sampled, 2.0f), 2.0f));
	Transform root = sampled.GetLocalTransform(0);
	TASK_CHECK(Near(root.position.x, 10.0f));
	TASK_CHECK(Near(root.position.y, 0.0f));
	TASK_CHECK(Near(root.position.z, 3.0f));
	return 0;
}

extern const task_case task_cases[] = {
	{"distance", "arc_length_keys_plateau", distance_arc_length_and_keys},
	{"distance", "loops_reverse_world_root", distance_loops_reverse_and_world},
	{"distance", "bounce_kept_root_stripped", distance_bounce_kept_and_root_stripped},
	{"distance", "missing_rotation_static", distance_missing_rotation_uses_static},
	{"distance", "large_loops_update_guard", distance_large_loop_count_and_update_guard},
	{"distance", "controller_copy_isolation", distance_controller_copy_isolation},
	{"handoff", "phase_match_and_blend", handoff_phase_match_and_progress},
	{"handoff", "interrupt_zero_same_clip", handoff_interrupt_zero_and_same_clip},
	{"handoff", "failure_recovery_isolation", handoff_failure_recovery_and_isolation},
	{"handoff", "rejected_call_keeps_fade", handoff_rejected_call_keeps_unfinished_fade},
	{"palette", "vertex_world_position", palette_vertex_world_position},
	{"invalid", "play_arguments", invalid_play_arguments},
	{"invalid", "clips_and_source_preservation", invalid_clips_and_source_preservation},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
