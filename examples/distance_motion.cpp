// Distance-driven playback example.
//
// Builds the same turning-with-pause skeleton and clip used by the tests,
// then drives CrossFadeController with signed path lengths instead of
// seconds: forward steps, a cross-fade onto a second clip with its phase
// matched by normalized distance, and finally walking backward across the
// loop boundary. The classic second-based Play/Update path is shown last to
// demonstrate that both modes coexist on the same controller type.
//
// Build and run: bash task_support/run.sh target (also builds this example)
#include <cstdio>
#include <cmath>
#include "checks/fixture.h"
#include "animation/CrossFadeController.h"

static float YawOf(const Transform& t) {
	return 2.0f * std::atan2(t.rotation.y, t.rotation.w);
}

int main() {
	Skeleton skeleton = makeSkeleton();
	Clip walk = makeClip();        // cycle length L = 3 distance units
	Clip wide = makeClip(2, 3);    // XZ doubled, L = 6

	CrossFadeController ctrl(skeleton);
	Transform start;
	start.position = vec3(0, 0, 0);
	start.rotation = quat();
	start.scale = vec3(1, 1, 1);
	if (!ctrl.PlayDistance(&walk, 0, start)) {
		std::printf("PlayDistance rejected the clip\n");
		return 1;
	}

	std::printf("distance units follow the root position track "
		"(same units as the XZ keys)\n");
	const double steps[] = { 1.0, 0.5, 1.5 };
	for (double ds : steps) {
		if (!ctrl.AdvanceDistance(ds)) {
			std::printf("AdvanceDistance(%g) failed\n", ds);
			return 1;
		}
		Transform w = ctrl.GetRootWorld();
		std::printf("forward ds=%4.1f source=%5.2f world=(%6.3f,%6.3f) "
			"yaw=%6.3f\n", ds, ctrl.GetSourceTime(), w.position.x,
			w.position.z, YawOf(w));
	}

	// Switch clips: the new action starts on the same normalized phase and
	// the world root does not jump.
	Transform before = ctrl.GetRootWorld();
	if (!ctrl.FadeToDistance(&wide, 2.0)) {
		std::printf("FadeToDistance rejected the clip\n");
		return 1;
	}
	Transform after = ctrl.GetRootWorld();
	std::printf("faded to wider clip, source=%5.2f, world delta=(%g,%g)\n",
		ctrl.GetSourceTime(),
		(double)after.position.x - before.position.x,
		(double)after.position.z - before.position.z);
	ctrl.AdvanceDistance(2.0); // complete the blend

	// Walk backward across the cycle boundary: negative ds consumes fade
	// distance too and keeps the same distance-to-time mapping.
	for (int i = 0; i < 4; ++i) {
		if (!ctrl.AdvanceDistance(-1.5)) {
			std::printf("reverse AdvanceDistance failed\n");
			return 1;
		}
		Transform w = ctrl.GetRootWorld();
		std::printf("reverse ds=-1.5 source=%5.2f world=(%6.3f,%6.3f) "
			"yaw=%6.3f\n", ctrl.GetSourceTime(), w.position.x,
			w.position.z, YawOf(w));
	}

	// The classic second-based path still exists and is independent.
	CrossFadeController timed(skeleton);
	timed.Play(&walk);
	timed.Update(0.5f);
	std::printf("time-based Update still works: source pose root x=%5.2f\n",
		timed.GetCurrentPose().GetLocalTransform(0).position.x);
	std::printf("DISTANCE_EXAMPLE_COMPLETE\n");
	return 0;
}
