#pragma once

// Shared production pose/skinning evaluation core.
//
// Both SkeletalModel::Update (ordinary playback, float outputs) and the
// continuous SkinSweep query (double-precision temporal search) evaluate the
// same animation sampling -> full parent-chain FK -> globalInverse * chain *
// Offset -> all-weight LBS path implemented here.  The sweep never mutates the
// model and never calls Update; Update merely casts this core's double pose
// back into the existing float vertex / FinalTransformation storage.
//
// Time convention: all sampling functions take *tick time* (the same units as
// sNodeAnimationKey::Time and sAnimation::Duration, i.e. seconds *
// TicksPerSecond).  Callers working in seconds multiply by TicksPerSecond.
//
// Interpolation rules (see task_support/sweep-contract.md):
//   * input floats are promoted to double before any arithmetic;
//   * quaternion keys are normalized and each segment uses the shortest
//     hemisphere (a sign flip of either key leaves the geometry unchanged);
//   * SLERP is used, switching to normalized linear interpolation when
//     dot > 1 - FLT_EPSILON;
//   * every real key boundary is a segment boundary; at an internal key the
//     right-hand interval is used; the final key is sampled at/after Duration.

#include "SkeletalModel.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace SA
{
namespace skineval
{

typedef glm::dvec3 DVec3;
typedef glm::dvec4 DVec4;
typedef glm::dmat3 DMat3;
typedef glm::dmat4 DMat4;
typedef glm::dquat DQuat;

inline DQuat PromoteQuat(const glm::quat& q)
{
	return DQuat(static_cast<double>(q.w), static_cast<double>(q.x),
	            static_cast<double>(q.y), static_cast<double>(q.z));
}

inline DVec3 PromoteVec3(const glm::vec3& v)
{
	return DVec3(static_cast<double>(v.x), static_cast<double>(v.y), static_cast<double>(v.z));
}

inline DMat4 PromoteMat4(const glm::mat4& m)
{
	DMat4 r(1.0);
	for (int c = 0; c < 4; ++c)
		for (int rw = 0; rw < 4; ++rw)
			r[c][rw] = static_cast<double>(m[c][rw]);
	return r;
}

inline glm::mat4 ToFloatMat4(const DMat4& m)
{
	glm::mat4 r(1.0f);
	for (int c = 0; c < 4; ++c)
		for (int rw = 0; rw < 4; ++rw)
			r[c][rw] = static_cast<float>(m[c][rw]);
	return r;
}

inline DQuat NormalizeQuat(const DQuat& q)
{
	double len = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
	if (!(len > 0.0) || !std::isfinite(len))
		return DQuat(1.0, 0.0, 0.0, 0.0);
	double inv = 1.0 / len;
	return DQuat(q.w * inv, q.x * inv, q.y * inv, q.z * inv);
}

inline DQuat QuatNormalizedLerp(const DQuat& a, const DQuat& b, double f)
{
	DQuat r(a.w * (1.0 - f) + b.w * f,
	        a.x * (1.0 - f) + b.x * f,
	        a.y * (1.0 - f) + b.y * f,
	        a.z * (1.0 - f) + b.z * f);
	return NormalizeQuat(r);
}

// Shortest-arc spherical interpolation with the contract's near-identity
// normalized-linear special case.  Both inputs are normalized inside.
inline DQuat QuatSlerpShortest(DQuat a, DQuat b, double f)
{
	a = NormalizeQuat(a);
	b = NormalizeQuat(b);

	double dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
	if (dot < 0.0)
	{
		dot = -dot;
		b = DQuat(-b.w, -b.x, -b.y, -b.z);
	}

	const double kLinearThreshold = 1.0 - static_cast<double>(std::numeric_limits<float>::epsilon());
	if (dot > kLinearThreshold)
		return QuatNormalizedLerp(a, b, f);

	dot = std::max(-1.0, std::min(1.0, dot));
	const double theta = std::acos(dot);
	const double sinTheta = std::sin(theta);
	if (!(sinTheta > 1e-300))
		return QuatNormalizedLerp(a, b, f);

	const double w0 = std::sin((1.0 - f) * theta) / sinTheta;
	const double w1 = std::sin(f * theta) / sinTheta;
	return NormalizeQuat(DQuat(a.w * w0 + b.w * w1,
	                           a.x * w0 + b.x * w1,
	                           a.y * w0 + b.y * w1,
	                           a.z * w0 + b.z * w1));
}

// Segment index for a keyed channel at tick time.  At an exact key boundary the
// right-hand interval is selected; times at/after the last key use the last
// segment with factor 1 at the final key (no wrap, no extrapolation).
template <typename TKey>
inline unsigned FindKeySegment(const std::vector<TKey>& keys, double tickTime)
{
	if (keys.size() <= 1)
		return 0;
	for (unsigned i = 0; i + 1 < static_cast<unsigned>(keys.size()); ++i)
	{
		if (tickTime < static_cast<double>(keys[i + 1].Time))
			return i;
	}
	return static_cast<unsigned>(keys.size()) - 2;
}

inline DVec3 SamplePosition(const sNodeAnimation& track, double tickTime)
{
	const std::vector<sNodeAnimationKey<glm::vec3> >& keys = track.PositionKeys;
	if (keys.empty())
		return DVec3(0.0);
	if (keys.size() == 1)
		return PromoteVec3(keys[0].Value);

	const unsigned i = FindKeySegment(keys, tickTime);
	const unsigned j = i + 1;
	const double t0 = static_cast<double>(keys[i].Time);
	const double t1 = static_cast<double>(keys[j].Time);
	const double span = t1 - t0;
	double f = (span > 0.0) ? (tickTime - t0) / span : 0.0;
	f = std::max(0.0, std::min(1.0, f));

	const DVec3 p0 = PromoteVec3(keys[i].Value);
	const DVec3 p1 = PromoteVec3(keys[j].Value);
	return p0 * (1.0 - f) + p1 * f;
}

inline DQuat SampleRotation(const sNodeAnimation& track, double tickTime)
{
	const std::vector<sNodeAnimationKey<glm::quat> >& keys = track.RotationKeys;
	if (keys.empty())
		return DQuat(1.0, 0.0, 0.0, 0.0);
	if (keys.size() == 1)
		return NormalizeQuat(PromoteQuat(keys[0].Value));

	const unsigned i = FindKeySegment(keys, tickTime);
	const unsigned j = i + 1;
	const double t0 = static_cast<double>(keys[i].Time);
	const double t1 = static_cast<double>(keys[j].Time);
	const double span = t1 - t0;
	double f = (span > 0.0) ? (tickTime - t0) / span : 0.0;
	f = std::max(0.0, std::min(1.0, f));

	return QuatSlerpShortest(PromoteQuat(keys[i].Value), PromoteQuat(keys[j].Value), f);
}

// Local node transform L(t) = T(translation) * R(rotation).  When a channel
// exists its sampled values replace NodeTransform entirely (matching the
// original player); otherwise the authored NodeTransform is constant.
inline DMat4 BuildLocalTransform(const sBone& bone, const sNodeAnimation* track, double tickTime)
{
	if (track != nullptr)
	{
		const DVec3 translation = SamplePosition(*track, tickTime);
		const DQuat rotation = SampleRotation(*track, tickTime);
		const DMat4 rotationM = glm::mat4_cast(rotation);
		const DMat4 translationM = glm::translate(DMat4(1.0), translation);
		return translationM * rotationM;
	}
	return PromoteMat4(bone.NodeTransform);
}

// Build the skinning palette P[b] = globalInverse * FK_chain(b) * OffsetMatrix[b]
// for every bone storage index, at the given tick time.  Pure: does not touch
// bone.FinalTransformation or any mesh vertex.  The skeleton is a single tree
// rooted at Bones[0] with child indices; storage order need not be parent
// first, so the traversal carries each parent's global transform explicitly.
inline void BuildPalette(const SkeletalModel& model, double tickTime, std::vector<DMat4>& palette)
{
	const sSkeleton& skeleton = model.GetSkeleton();
	const size_t boneCount = skeleton.Bones.size();
	palette.assign(boneCount, DMat4(1.0));
	if (boneCount == 0)
		return;

	const DMat4 globalInverse = PromoteMat4(model.GetGlobalInverseTransform());

	struct Frame
	{
		unsigned int boneIndex;
		DMat4 parentGlobal;
	};

	std::vector<Frame> stack;
	stack.reserve(boneCount);
	stack.push_back(Frame{0u, DMat4(1.0)});

	while (!stack.empty())
	{
		const Frame frame = stack.back();
		stack.pop_back();

		const sBone& bone = skeleton.Bones[frame.boneIndex];
		const sNodeAnimation* track = FindNodeAnim(model.GetAnimation(), bone.Name);
		const DMat4 local = BuildLocalTransform(bone, track, tickTime);
		const DMat4 global = frame.parentGlobal * local;

		palette[frame.boneIndex] = globalInverse * global * PromoteMat4(bone.OffsetMatrix);

		for (unsigned int c = 0; c < bone.NumChildren; ++c)
		{
			const unsigned int child = bone.pChildren[c];
			if (child < boneCount)
				stack.push_back(Frame{child, global});
		}
	}
}

// CPU LBS for one mesh with every stored nonzero weight, in double.
// out[v] = sum_bones sum_weights w * palette[bone] * pVertices[vertex].
inline void SkinMeshPositions(const SkeletalModel& model, unsigned int meshIndex,
                               const std::vector<DMat4>& palette, std::vector<DVec3>& outPositions)
{
	const sAnimatedMesh& mesh = model.GetMesh(meshIndex);
	outPositions.assign(mesh.NumVertices, DVec3(0.0));

	const sSkeleton& skeleton = model.GetSkeleton();
	for (unsigned int bi = 0; bi < skeleton.Bones.size() && bi < palette.size(); ++bi)
	{
		const sBone& bone = skeleton.Bones[bi];
		const DMat4& transform = palette[bi];
		for (unsigned int wi = 0; wi < bone.NumWeights; ++wi)
		{
			const sWeight& weight = bone.pWeights[wi];
			if (!(weight.Weight > 0.0f))
				continue;
			if (weight.VertexID >= mesh.NumVertices)
				continue; // validated earlier; keep the core robust

			const DVec3 in = PromoteVec3(mesh.pVertices[weight.VertexID]);
			const DVec4 skinned = transform * DVec4(in, 1.0);
			outPositions[weight.VertexID] += DVec3(skinned.x, skinned.y, skinned.z) *
			                                 static_cast<double>(weight.Weight);
		}
	}
}

// Weighted normal skinning (same palette linear part), normalized afterwards.
inline void SkinMeshNormals(const SkeletalModel& model, unsigned int meshIndex,
                            const std::vector<DMat4>& palette, std::vector<DVec3>& outNormals)
{
	const sAnimatedMesh& mesh = model.GetMesh(meshIndex);
	outNormals.assign(mesh.NumVertices, DVec3(0.0));

	const sSkeleton& skeleton = model.GetSkeleton();
	for (unsigned int bi = 0; bi < skeleton.Bones.size() && bi < palette.size(); ++bi)
	{
		const sBone& bone = skeleton.Bones[bi];
		const DMat3 rotation = glm::dmat3(palette[bi]);
		for (unsigned int wi = 0; wi < bone.NumWeights; ++wi)
		{
			const sWeight& weight = bone.pWeights[wi];
			if (!(weight.Weight > 0.0f))
				continue;
			if (weight.VertexID >= mesh.NumVertices || mesh.pNormals == nullptr)
				continue;
			const DVec3 in = PromoteVec3(mesh.pNormals[weight.VertexID]);
			outNormals[weight.VertexID] += (rotation * in) * static_cast<double>(weight.Weight);
		}
	}

	for (unsigned int v = 0; v < mesh.NumVertices; ++v)
	{
		const double len = glm::length(outNormals[v]);
		if (len > 1e-300)
			outNormals[v] /= len;
		else
			outNormals[v] = DVec3(0.0, 0.0, 1.0);
	}
}

} // namespace skineval
} // namespace SA
