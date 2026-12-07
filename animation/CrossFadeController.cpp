#include "CrossFadeController.h"
#include "Blending.h"
#include <cmath>

namespace {
	const double kPi = 3.14159265358979323846;
	const float kRigidEps = 1e-4f;

	bool FiniteD(double v) { return std::isfinite(v); }

	double WrapAngle(double a) {
		while (a > kPi) { a -= 2.0 * kPi; }
		while (a <= -kPi) { a += 2.0 * kPi; }
		return a;
	}

	struct Planar {
		double x, z, angle;
	};

	Planar Compose(const Planar& a, const Planar& b) {
		Planar out;
		double ca = std::cos(a.angle);
		double sa = std::sin(a.angle);
		out.angle = WrapAngle(a.angle + b.angle);
		out.x = a.x + ca * b.x - sa * b.z;
		out.z = a.z + sa * b.x + ca * b.z;
		return out;
	}

	Planar Inverse(const Planar& p) {
		Planar out;
		out.angle = -p.angle;
		double ca = std::cos(out.angle);
		double sa = std::sin(out.angle);
		out.x = ca * (-p.x) - sa * (-p.z);
		out.z = sa * (-p.x) + ca * (-p.z);
		return out;
	}

	bool IsYOnlyUnitQuat(const quat& q) {
		if (!std::isfinite(q.x) || !std::isfinite(q.y) ||
			!std::isfinite(q.z) || !std::isfinite(q.w)) {
			return false;
		}
		if (std::fabs(q.x) > kRigidEps || std::fabs(q.z) > kRigidEps) {
			return false;
		}
		float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
		return std::fabs(n - 1.0f) <= kRigidEps;
	}

	bool IsUnitScale(const vec3& s) {
		return std::isfinite(s.x) && std::isfinite(s.y) &&
			std::isfinite(s.z) &&
			std::fabs(s.x - 1.0f) <= kRigidEps &&
			std::fabs(s.y - 1.0f) <= kRigidEps &&
			std::fabs(s.z - 1.0f) <= kRigidEps;
	}
}

CrossFadeController::CrossFadeController() {
	mClip = 0;
	mTime = 0.0f;
	mWasSkeletonSet = false;
	mDistanceActive = false;
	mRoot = 0;
	mMotion = 0;
	mDistance = 0.0;
	mSourceTime = 0.0;
	mWorldX = mWorldZ = mWorldAngle = 0.0;
	mWorldY = 0.0f;
	mWorldScale = vec3(1, 1, 1);
	mFading = false;
}

CrossFadeController::CrossFadeController(Skeleton& skeleton) {
	mClip = 0;
	mTime = 0.0f;
	mDistanceActive = false;
	mRoot = 0;
	mMotion = 0;
	mDistance = 0.0;
	mSourceTime = 0.0;
	mWorldX = mWorldZ = mWorldAngle = 0.0;
	mWorldY = 0.0f;
	mWorldScale = vec3(1, 1, 1);
	mFading = false;
	SetSkeleton(skeleton);
}

void CrossFadeController::SetSkeleton(Skeleton& skeleton) {
	mSkeleton = skeleton;
	mPose = mSkeleton.GetRestPose();
	mWasSkeletonSet = true;
}

void CrossFadeController::Play(Clip* target) {
	// Leaving distance mode: the second-based path owns mPose again.
	mDistanceActive = false;
	mFading = false;
	mFade = DistanceFade();
	mMotion = 0;
	mTargets.clear();
	mClip = target;
	mPose = mSkeleton.GetRestPose();
	mTime = target->GetStartTime();
}

void CrossFadeController::FadeTo(Clip* target, float fadeTime) {
	if (mClip == 0) {
		Play(target);
		return;
	}

	if (mTargets.size() >= 1) {
		if (mTargets[mTargets.size() - 1].mClip == target) {
			return;
		}
	}
	else {
		if (mClip == target) {
			return;
		}
	}

	mTargets.push_back(CrossFadeTarget(target, mSkeleton.GetRestPose(), fadeTime));
}

void CrossFadeController::Update(float dt) {
	// The distance mode is driven exclusively by AdvanceDistance.
	if (mDistanceActive) {
		return;
	}
	if (mClip == 0 || !mWasSkeletonSet) {
		return;
	}

	unsigned int numTargets = mTargets.size();
	for (unsigned int i = 0; i < numTargets; ++i) {
		if (mTargets[i].mElapsed >= mTargets[i].mDuration) {
			mClip = mTargets[i].mClip;
			mTime = mTargets[i].mTime;
			mPose = mTargets[i].mPose;

			mTargets.erase(mTargets.begin() + i);
			break;
		}
	}
	numTargets = mTargets.size();
	mPose = mSkeleton.GetRestPose();
	mTime = mClip->Sample(mPose, mTime + dt);

	for (unsigned int i = 0; i < numTargets; ++i) {
		CrossFadeTarget& target = mTargets[i];
		target.mTime = target.mClip->Sample(target.mPose, target.mTime + dt);
		target.mElapsed += dt;
		float t = target.mElapsed / target.mDuration;
		if (t > 1.0f) { t = 1.0f; }

		Blend(mPose, mPose, target.mPose, t, -1);
	}
}

Pose& CrossFadeController::GetCurrentPose() {
	return mPose;
}

Clip* CrossFadeController::GetcurrentClip() {
	return mClip;
}

// ---------------------------------------------------------------------------
// Distance-driven mode
// ---------------------------------------------------------------------------

DistanceMotion* CrossFadeController::FindOrBuildMotion(Clip* clip,
	unsigned int root) {
	if (clip == 0) {
		return 0;
	}
	for (MotionCacheEntry& entry : mMotionCache) {
		if (entry.clip == clip && entry.root == root) {
			return entry.motion->IsValid() ? entry.motion.get() : 0;
		}
	}
	Transform restRoot = mSkeleton.GetRestPose().GetLocalTransform(root);
	std::shared_ptr<DistanceMotion> motion =
		std::make_shared<DistanceMotion>();
	if (!motion->Build(*clip, root, restRoot.rotation)) {
		// The clip is only read, so nothing is rolled back. Failures are not
		// cached: a corrected clip or a different skeleton's rest rotation
		// can be retried on the next call.
		return 0;
	}
	DistanceMotion* result = motion.get();
	MotionCacheEntry entry;
	entry.clip = clip;
	entry.root = root;
	entry.motion = motion;
	mMotionCache.push_back(std::move(entry));
	return result;
}

bool CrossFadeController::ValidateWorld(const Transform& world) {
	if (!std::isfinite(world.position.x) ||
		!std::isfinite(world.position.y) ||
		!std::isfinite(world.position.z)) {
		return false;
	}
	if (!IsYOnlyUnitQuat(world.rotation) || !IsUnitScale(world.scale)) {
		return false;
	}
	return true;
}

void CrossFadeController::SampleDerootedPose(Clip* clip,
	DistanceMotion* motion, double distance, Pose& out) {
	out = mSkeleton.GetRestPose();
	long long loops;
	double remainder;
	motion->Split(distance, loops, remainder);
	double u = motion->SourceTime(remainder);
	clip->Sample(out, (float)u);

	// G(u): the root has no parent, so its local transform is the whole
	// source root rigid body. Strip the planar part (XZ translation, Y
	// rotation); the vertical bounce survives and rotation/scale go unit.
	Transform g = out.GetLocalTransform(mRoot);
	Transform planar;
	planar.position = vec3(g.position.x, 0.0f, g.position.z);
	planar.rotation = g.rotation;
	planar.scale = vec3(1, 1, 1);
	out.SetLocalTransform(mRoot, combine(inverse(planar), g));
}

void CrossFadeController::ApplyWorldDelta(double oldX, double oldZ,
	double oldAngle, double newX, double newZ, double newAngle) {
	Planar ep = { oldX, oldZ, oldAngle };
	Planar en = { newX, newZ, newAngle };
	Planar delta = Compose(Inverse(ep), en);
	double ca = std::cos(mWorldAngle);
	double sa = std::sin(mWorldAngle);
	mWorldAngle = WrapAngle(mWorldAngle + delta.angle);
	mWorldX += ca * delta.x - sa * delta.z;
	mWorldZ += sa * delta.x + ca * delta.z;
}

void CrossFadeController::RefreshDistanceOutput() {
	if (!mFading) {
		SampleDerootedPose(mClip, mMotion, mDistance, mPose);
		mSourceTime = mMotion->TimeForDistance(mDistance);
		return;
	}

	// During a fade the old clip is never sampled again: blend straight
	// from the frozen output toward the new clip's de-rooted pose, so the
	// two source root tracks can never mix.
	Pose targetPose = mSkeleton.GetRestPose();
	SampleDerootedPose(mFade.clip, mFade.motion, mFade.distance,
		targetPose);
	float weight = 1.0f;
	if (mFade.fadeDistance > 0.0) {
		weight = (float)(mFade.traveled / mFade.fadeDistance);
		if (weight < 0.0f) { weight = 0.0f; }
		if (weight > 1.0f) { weight = 1.0f; }
	}
	Blend(mPose, mFade.basePose, targetPose, weight, -1);
	mSourceTime = mFade.motion->TimeForDistance(mFade.distance);
}

void CrossFadeController::FinalizeFade() {
	mClip = mFade.clip;
	mMotion = mFade.motion;
	mDistance = mFade.distance;
	mFading = false;
	mFade = DistanceFade();
	SampleDerootedPose(mClip, mMotion, mDistance, mPose);
	mSourceTime = mMotion->TimeForDistance(mDistance);
}

bool CrossFadeController::PlayDistance(Clip* target, unsigned int root,
	const Transform& world) {
	if (!mWasSkeletonSet || target == 0) {
		return false;
	}
	unsigned int numJoints = mSkeleton.GetRestPose().Size();
	if (root >= numJoints) {
		return false;
	}
	if (mSkeleton.GetRestPose().GetParent(root) >= 0) {
		return false; // the specified joint must be the parentless root
	}
	if (!ValidateWorld(world)) {
		return false;
	}
	DistanceMotion* motion = FindOrBuildMotion(target, root);
	if (motion == 0) {
		return false;
	}

	// All validation passed; commit the new distance mode.
	mDistanceActive = true;
	mRoot = root;
	mClip = target;
	mMotion = motion;
	mDistance = 0.0;
	mFading = false;
	mFade = DistanceFade();
	mTargets.clear();

	mWorldX = world.position.x;
	mWorldY = world.position.y;
	mWorldZ = world.position.z;
	mWorldScale = world.scale;
	mWorldAngle = 2.0 * std::atan2((double)world.rotation.y,
		(double)world.rotation.w);

	SampleDerootedPose(target, motion, 0.0, mPose);
	mSourceTime = motion->GetStartTime();
	return true;
}

bool CrossFadeController::FadeToDistance(Clip* target,
	double fadeDistance) {
	if (!mDistanceActive || target == 0 || !FiniteD(fadeDistance) ||
		fadeDistance < 0.0) {
		return false;
	}
	DistanceMotion* motion = FindOrBuildMotion(target, mRoot);
	if (motion == 0) {
		return false;
	}

	// Freeze the de-rooted pose actually output right now. If a fade was
	// already running this is the blended result, not the original clip.
	Pose frozen = mPose;

	// Match the normalized distance phase of the currently driving clip.
	DistanceMotion* oldMotion = mFading ? mFade.motion : mMotion;
	double oldDistance = mFading ? mFade.distance : mDistance;
	long long loops;
	double remainder;
	oldMotion->Split(oldDistance, loops, remainder);
	double phase = remainder / oldMotion->GetLength();
	double startDistance = phase * motion->GetLength();

	DistanceFade fade;
	fade.clip = target;
	fade.motion = motion;
	fade.basePose = frozen;
	fade.startDistance = startDistance;
	fade.distance = startDistance;
	fade.fadeDistance = fadeDistance;
	fade.traveled = 0.0;
	mFade = fade;
	mFading = true;
	// The output pose stays on the frozen blend (weight zero); only the
	// target action's phase becomes the reported source time.
	mSourceTime = motion->TimeForDistance(startDistance);

	if (fadeDistance == 0.0) {
		// Instant switch: the pose swaps but the world root does not jump.
		FinalizeFade();
	}
	return true;
}

bool CrossFadeController::AdvanceDistance(double ds) {
	if (!mDistanceActive || !FiniteD(ds)) {
		return false;
	}

	DistanceMotion* driven = mFading ? mFade.motion : mMotion;
	double drivenPrev = mFading ? mFade.distance : mDistance;
	double drivenNext = drivenPrev + ds;
	// Supported query range: accumulated distance within 10000 cycles.
	// Validate before touching any state so a rejected step is a no-op.
	const long long kMaxLoops = 10000;
	if (std::fabs(drivenNext) >
		(double)kMaxLoops * driven->GetLength() + 1e-9) {
		return false;
	}
	if (mFading && std::fabs(mDistance + ds) >
		(double)kMaxLoops * mMotion->GetLength() + 1e-9) {
		return false;
	}

	// Move the world root by the driving clip's unfolded rigid motion, as
	// one rigid delta for the whole step so turning accumulates across loops.
	double oldX, oldZ, oldAngle, newX, newZ, newAngle;
	driven->Evaluate(drivenPrev, oldX, oldZ, oldAngle);
	driven->Evaluate(drivenNext, newX, newZ, newAngle);
	ApplyWorldDelta(oldX, oldZ, oldAngle, newX, newZ, newAngle);

	mDistance += ds;
	if (mFading) {
		mFade.distance += ds;
		mFade.traveled += std::fabs(ds);
		RefreshDistanceOutput();
		if (mFade.traveled >= mFade.fadeDistance) {
			FinalizeFade();
		}
		return true;
	}
	RefreshDistanceOutput();
	return true;
}

Transform CrossFadeController::GetRootWorld() {
	Transform result;
	result.position = vec3((float)mWorldX, mWorldY, (float)mWorldZ);
	result.rotation = quat(0.0f,
		(float)std::sin(mWorldAngle * 0.5), 0.0f,
		(float)std::cos(mWorldAngle * 0.5));
	result.scale = mWorldScale;
	return result;
}

double CrossFadeController::GetSourceTime() {
	return mSourceTime;
}
