#ifndef _H_CROSSFADECONTROLLER_
#define _H_CROSSFADECONTROLLER_

#include <memory>
#include <vector>
#include "CrossFadeTarget.h"
#include "Skeleton.h"
#include "DistanceMotion.h"

class CrossFadeController {
protected:
	struct MotionCacheEntry {
		Clip* clip;
		unsigned int root;
		std::shared_ptr<DistanceMotion> motion;
	};
	struct DistanceFade {
		Clip* clip;
		DistanceMotion* motion;
		Pose basePose;          // frozen de-rooted output at fade start
		double startDistance;   // new clip distance at the matched phase
		double distance;        // accumulated distance on the new clip
		double fadeDistance;
		double traveled;
	};

	std::vector<CrossFadeTarget> mTargets;
	Clip* mClip;
	float mTime;
	Pose mPose;
	Skeleton mSkeleton;
	bool mWasSkeletonSet;

	// Distance-driven mode. It is fully independent of the second-based
	// Play/FadeTo/Update path: Update() never touches any of this state.
	bool mDistanceActive;
	unsigned int mRoot;
	DistanceMotion* mMotion;
	double mDistance;
	double mSourceTime;
	std::vector<MotionCacheEntry> mMotionCache;
	// World root W, kept in double precision on the XZ/Y-yaw plane.
	double mWorldX, mWorldZ, mWorldAngle;
	float mWorldY;
	vec3 mWorldScale;
	// Active distance cross-fade, if any.
	bool mFading;
	DistanceFade mFade;

	DistanceMotion* FindOrBuildMotion(Clip* clip, unsigned int root);
	bool ValidateWorld(const Transform& world);
	void SampleDerootedPose(Clip* clip, DistanceMotion* motion,
		double distance, Pose& out);
	void ApplyWorldDelta(double oldX, double oldZ, double oldAngle,
		double newX, double newZ, double newAngle);
	void RefreshDistanceOutput();
	void FinalizeFade();
public:
	CrossFadeController();
	CrossFadeController(Skeleton& skeleton);
	void SetSkeleton(Skeleton& skeleton);
	void Play(Clip* target);
	void FadeTo(Clip* target, float fadeTime);
	void Update(float dt);
	Pose& GetCurrentPose();
	Clip* GetcurrentClip();

	// Distance-driven playback. ds is a signed path length in the same
	// units as the root position track; only AdvanceDistance moves this
	// mode forward or backward.
	bool PlayDistance(Clip* target, unsigned int root,
		const Transform& world);
	bool FadeToDistance(Clip* target, double fadeDistance);
	bool AdvanceDistance(double ds);
	Transform GetRootWorld();
	double GetSourceTime();
};

#endif
