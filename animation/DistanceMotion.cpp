#include "DistanceMotion.h"
#include "Track.h"
#include "Interpolation.h"
#include <cmath>

namespace {
	const double kPi = 3.14159265358979323846;
	const float kRootEps = 1e-4f;

	bool FiniteF(float v) { return std::isfinite(v); }

	double WrapAngle(double a) {
		while (a > kPi) { a -= 2.0 * kPi; }
		while (a <= -kPi) { a += 2.0 * kPi; }
		return a;
	}

	double QuatYAngle(const quat& q) {
		return 2.0 * std::atan2((double)q.y, (double)q.w);
	}

	bool IsYOnlyUnitQuat(const quat& q) {
		if (!std::isfinite(q.x) || !std::isfinite(q.y) ||
			!std::isfinite(q.z) || !std::isfinite(q.w)) {
			return false;
		}
		if (std::fabs(q.x) > kRootEps || std::fabs(q.z) > kRootEps) {
			return false;
		}
		float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
		return std::fabs(n - 1.0f) <= kRootEps;
	}

	bool IsUnitScale(const vec3& s) {
		return std::fabs(s.x - 1.0f) <= kRootEps &&
			std::fabs(s.y - 1.0f) <= kRootEps &&
			std::fabs(s.z - 1.0f) <= kRootEps;
	}

	// A planar rigid body: rotation about Y plus XZ translation.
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

	// Rigid-body integer power by binary exponentiation (k may be negative).
	Planar Power(Planar p, long long k) {
		if (k < 0) {
			p = Inverse(p);
			k = -k;
		}
		Planar result = { 0.0, 0.0, 0.0 };
		unsigned long long e = (unsigned long long)k;
		while (e != 0) {
			if (e & 1ULL) {
				result = Compose(result, p);
			}
			e >>= 1;
			if (e != 0) {
				p = Compose(p, p);
			}
		}
		return result;
	}
}

DistanceMotion::DistanceMotion() {
	mStartTime = 0.0;
	mEndTime = 0.0;
	mLength = 0.0;
	mStartAngle = 0.0;
	mCycAngle = 0.0;
	mCycX = 0.0;
	mCycZ = 0.0;
	mStaticRotation = quat();
	mHasRotation = false;
	mValid = false;
}

bool DistanceMotion::Build(Clip& clip, unsigned int root,
	const quat& staticRotation) {
	mKeys.clear();
	mRotKeys.clear();
	mValid = false;

	if (!clip.GetLooping() || !(clip.GetDuration() > 0.0f)) {
		return false;
	}
	float a = clip.GetStartTime();
	float b = clip.GetEndTime();
	if (!FiniteF(a) || !FiniteF(b)) {
		return false;
	}
	if (!std::isfinite(staticRotation.x) ||
		!std::isfinite(staticRotation.y) ||
		!std::isfinite(staticRotation.z) ||
		!std::isfinite(staticRotation.w)) {
		return false;
	}

	// Locate the root transform track without creating one.
	int trackIndex = -1;
	for (unsigned int i = 0; i < clip.Size(); ++i) {
		if (clip.GetIdAtIndex(i) == root) {
			trackIndex = (int)i;
			break;
		}
	}
	if (trackIndex < 0) {
		return false;
	}
	TransformTrack& rootTrack = clip[clip.GetIdAtIndex(trackIndex)];
	VectorTrack& pos = rootTrack.GetPositionTrack();
	QuaternionTrack& rot = rootTrack.GetRotationTrack();
	VectorTrack& scl = rootTrack.GetScaleTrack();

	if (pos.Size() < 2 || pos.GetInterpolation() != Interpolation::Linear) {
		return false;
	}
	if (std::fabs(pos[0].mTime - a) > kRootEps ||
		std::fabs(pos[pos.Size() - 1].mTime - b) > kRootEps) {
		return false;
	}

	mHasRotation = rot.Size() > 1;
	if (mHasRotation &&
		rot.GetInterpolation() != Interpolation::Linear) {
		return false;
	}
	// Without a rotation track the static rotation carries the root; the
	// planar rigid-body math requires that static rotation to be Y-only.
	if (!mHasRotation && !IsYOnlyUnitQuat(staticRotation)) {
		return false;
	}

	// Accumulate the XZ arc length S(u) over adjacent position keys.
	unsigned int n = pos.Size();
	mKeys.resize(n);
	double accumulated = 0.0;
	for (unsigned int i = 0; i < n; ++i) {
		Frame<3>& f = pos[i];
		if (!std::isfinite(f.mTime) || !FiniteF(f.mValue[0]) ||
			!FiniteF(f.mValue[1]) || !FiniteF(f.mValue[2])) {
			mKeys.clear();
			return false;
		}
		if (f.mTime < a - kRootEps || f.mTime > b + kRootEps) {
			mKeys.clear();
			return false;
		}
		if (i > 0 && f.mTime <= pos[i - 1].mTime) {
			mKeys.clear();
			return false;
		}
		double x = f.mValue[0];
		double z = f.mValue[2];
		if (i > 0) {
			double dx = x - mKeys[i - 1].x;
			double dz = z - mKeys[i - 1].z;
			accumulated += std::sqrt(dx * dx + dz * dz);
		}
		mKeys[i].time = f.mTime;
		mKeys[i].x = x;
		mKeys[i].y = f.mValue[1];
		mKeys[i].z = z;
		mKeys[i].dist = accumulated;
	}
	if (!(accumulated > 0.0)) {
		mKeys.clear();
		return false;
	}

	// Rotation keys: Y-only unit quaternions, shortest-arc interpolation.
	if (mHasRotation) {
		mRotKeys.resize(rot.Size());
		for (unsigned int i = 0; i < rot.Size(); ++i) {
			Frame<4>& f = rot[i];
			quat q(f.mValue[0], f.mValue[1], f.mValue[2], f.mValue[3]);
			if (!std::isfinite(f.mTime) || !IsYOnlyUnitQuat(q)) {
				mKeys.clear();
				mRotKeys.clear();
				return false;
			}
			if (f.mTime < a - kRootEps || f.mTime > b + kRootEps) {
				mKeys.clear();
				mRotKeys.clear();
				return false;
			}
			if (i > 0 && f.mTime <= rot[i - 1].mTime) {
				mKeys.clear();
				mRotKeys.clear();
				return false;
			}
			mRotKeys[i].time = f.mTime;
			mRotKeys[i].angle = QuatYAngle(q);
		}
	}

	// Root scale stays one whenever it is authored.
	if (scl.Size() > 1) {
		for (unsigned int i = 0; i < scl.Size(); ++i) {
			Frame<3>& f = scl[i];
			if (!std::isfinite(f.mTime) ||
				!IsUnitScale(vec3(f.mValue[0], f.mValue[1], f.mValue[2]))) {
				mKeys.clear();
				mRotKeys.clear();
				return false;
			}
		}
	}

	mStartTime = a;
	mEndTime = b;
	mLength = accumulated;
	mStaticRotation = staticRotation;
	mStartAngle = mHasRotation ? mRotKeys[0].angle
		: QuatYAngle(staticRotation);

	// C = Q(b): the end-to-start chord expressed in the G(a) frame and the
	// wrapped end-to-start Y rotation.
	double dxb = mKeys[n - 1].x - mKeys[0].x;
	double dzb = mKeys[n - 1].z - mKeys[0].z;
	double cosA = std::cos(-mStartAngle);
	double sinA = std::sin(-mStartAngle);
	mCycX = cosA * dxb - sinA * dzb;
	mCycZ = sinA * dxb + cosA * dzb;
	double endAngle = AngleAtTime(b);
	mCycAngle = WrapAngle(endAngle - mStartAngle);

	mValid = true;
	return true;
}

bool DistanceMotion::IsValid() const {
	return mValid;
}

double DistanceMotion::GetLength() const {
	return mLength;
}

double DistanceMotion::GetStartTime() const {
	return mStartTime;
}

double DistanceMotion::GetEndTime() const {
	return mEndTime;
}

int DistanceMotion::FindSegment(double r) const {
	// First segment whose upper end reaches r: a zero-length plateau thus
	// resolves to its earliest key.
	for (unsigned int i = 0; i + 1 < mKeys.size(); ++i) {
		if (mKeys[i + 1].dist >= r) {
			return (int)i;
		}
	}
	return (int)mKeys.size() - 2;
}

double DistanceMotion::SourceTime(double remainder) const {
	if (!mValid) {
		return mStartTime;
	}
	if (remainder <= 0.0) {
		return mStartTime; // r = 0 is fixed at a
	}
	int i = FindSegment(remainder);
	double d0 = mKeys[i].dist;
	double d1 = mKeys[i + 1].dist;
	double frac = 0.0;
	if (d1 > d0) {
		frac = (remainder - d0) / (d1 - d0);
		if (frac < 0.0) { frac = 0.0; }
		if (frac > 1.0) { frac = 1.0; }
	}
	return mKeys[i].time + frac * (mKeys[i + 1].time - mKeys[i].time);
}

void DistanceMotion::Split(double distance, long long& loops,
	double& remainder) const {
	double fl = std::floor(distance / mLength);
	loops = (long long)fl;
	remainder = distance - fl * mLength;
	double tol = 1e-12 * (mLength > 1.0 ? mLength : 1.0);
	if (remainder < 0.0 && remainder > -tol) {
		remainder = 0.0;
	}
	if (remainder >= mLength - tol) {
		remainder = 0.0;
		loops += 1;
	}
}

double DistanceMotion::TimeForDistance(double distance) const {
	long long k;
	double r;
	Split(distance, k, r);
	return SourceTime(r);
}

double DistanceMotion::AngleAtTime(double time) const {
	if (!mHasRotation) {
		return QuatYAngle(mStaticRotation);
	}
	unsigned int n = (unsigned int)mRotKeys.size();
	if (time <= mRotKeys[0].time) {
		return mRotKeys[0].angle;
	}
	if (time >= mRotKeys[n - 1].time) {
		return mRotKeys[n - 1].angle;
	}
	for (unsigned int i = 0; i + 1 < n; ++i) {
		if (time <= mRotKeys[i + 1].time) {
			double span = mRotKeys[i + 1].time - mRotKeys[i].time;
			double t = span <= 0.0 ? 0.0
				: (time - mRotKeys[i].time) / span;
			double delta = WrapAngle(
				mRotKeys[i + 1].angle - mRotKeys[i].angle);
			return mRotKeys[i].angle + t * delta;
		}
	}
	return mRotKeys[n - 1].angle;
}

void DistanceMotion::Evaluate(double distance, double& ex, double& ez,
	double& eAngle) const {
	long long k;
	double r;
	Split(distance, k, r);
	double u = SourceTime(r);

	// Root XZ at the source time, linear between adjacent position keys.
	double px = mKeys[mKeys.size() - 1].x;
	double pz = mKeys[mKeys.size() - 1].z;
	for (unsigned int i = 0; i + 1 < mKeys.size(); ++i) {
		if (u <= mKeys[i + 1].time) {
			double span = mKeys[i + 1].time - mKeys[i].time;
			double t = span <= 0.0 ? 0.0 : (u - mKeys[i].time) / span;
			px = mKeys[i].x + t * (mKeys[i + 1].x - mKeys[i].x);
			pz = mKeys[i].z + t * (mKeys[i + 1].z - mKeys[i].z);
			break;
		}
	}

	// Q(u) = inverse(G(a)) * G(u), planar part only.
	double dx = px - mKeys[0].x;
	double dz = pz - mKeys[0].z;
	double cosA = std::cos(-mStartAngle);
	double sinA = std::sin(-mStartAngle);
	Planar q;
	q.x = cosA * dx - sinA * dz;
	q.z = sinA * dx + cosA * dz;
	q.angle = WrapAngle(AngleAtTime(u) - mStartAngle);

	Planar c = { mCycX, mCycZ, mCycAngle };
	Planar e = Compose(Power(c, k), q);
	ex = e.x;
	ez = e.z;
	eAngle = e.angle;
}
