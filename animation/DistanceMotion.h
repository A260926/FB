#ifndef _H_DISTANCEMOTION_
#define _H_DISTANCEMOTION_

#include <vector>
#include "Clip.h"
#include "Transform.h"

// Immutable distance description of one looping Clip, sampled at its root
// joint. Building it only reads the Clip: endpoint keys are read straight
// from the frame arrays, so the Clip's looping flag never has to be touched.
//
// Path-length and rigid-body math runs in double precision; floats only
// appear where source track values and engine Transform/quat types require.
class DistanceMotion {
protected:
	struct Key {
		double time;   // source time of the root position key
		double x, z;   // root XZ position
		double y;      // root height (bounce, excluded from root motion)
		double dist;   // S(time), accumulated XZ arc length
	};
	struct RotKey {
		double time;
		double angle;  // G(u) rotation about Y
	};

	std::vector<Key> mKeys;
	std::vector<RotKey> mRotKeys; // empty: root rotation is the static value
	double mStartTime;
	double mEndTime;
	double mLength;               // L = S(b), always > 0 on a valid motion
	double mStartAngle;           // rotation of G(a) about Y
	double mCycAngle;             // C = Q(b), rotation about Y
	double mCycX, mCycZ;          // C translation, expressed in the G(a) frame
	quat mStaticRotation;         // used when the rotation track is missing
	bool mHasRotation;
	bool mValid;

	int FindSegment(double r) const;
	double AngleAtTime(double time) const;
public:
	DistanceMotion();

	// Analyses clip/root. Returns false (and leaves this object invalid) for
	// non-looping or zero-duration clips, bad root tracks, zero path length
	// or any non-finite source data. Never writes to the clip.
	bool Build(Clip& clip, unsigned int root, const quat& staticRotation);
	bool IsValid() const;

	double GetLength() const;
	double GetStartTime() const;
	double GetEndTime() const;

	// Split a signed total distance with floor division: d = loops*L + r,
	// r in [0, L). Exact multiples of L land on r = 0.
	void Split(double distance, long long& loops, double& remainder) const;
	// Earliest source time u in [a, b) with S(u) = remainder; r = 0 -> a.
	double SourceTime(double remainder) const;
	// Convenience: source time for a full signed distance.
	double TimeForDistance(double distance) const;

	// Unfolded root rigid body E(d) = C^loops * Q(u): XZ translation and Y
	// rotation relative to G(a), composed as rigid bodies (no per-loop
	// coordinate accumulation).
	void Evaluate(double distance, double& ex, double& ez,
		double& eAngle) const;
};

#endif
