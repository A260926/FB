#pragma once

// SkeletalAnimation adjoint skinning API.
//
// RecordSkinning samples the animation at a set of times and stores everything
// needed to differentiate the skinned surface with respect to the animation
// key values.  BackpropSkinning consumes that immutable record plus a set of
// vertex cotangents and accumulates the derivative of
//
//     sum_i cotangent_i . position_i
//
// with respect to every translation key value and every rotation key value.
//
// Rotation key gradients are derivatives with respect to the three-vector
// "right perturbation" delta of  q -> q * Exp(delta), where Exp maps a rotation
// vector to a unit quaternion.  They are *not* gradients with respect to the
// four quaternion components.
//
// The tape owns copies of every value and index the reverse pass needs: it
// remains valid after the source SkeletalModel is destroyed, after the
// animation is edited, and after another tape is recorded.  A tape may be
// back-propagated repeatedly with different cotangents; each call accumulates
// from zero.

#include "SkeletalModel.h"

#include <cstddef>
#include <utility>
#include <vector>

namespace SA
{
	// Gradient for a single animation channel, in the original key order.
	struct SkinningKeyGradient
	{
		std::vector<glm::dvec3> positionKeys;
		std::vector<glm::dvec3> rotationKeys;
	};

	// Gradient report.  channels mirrors
	// SkeletalModel::GetAnimation().NodeAnimations (same channels, same keys).
	// The visit counters come from the reverse loops that actually executed in
	// the most recent BackpropSkinning call.
	struct SkinningGradient
	{
		std::vector<SkinningKeyGradient> channels;
		std::size_t reverseBoneVisits = 0;
		std::size_t reverseInfluenceVisits = 0;
	};

	namespace detail
	{
		// Sampling decision and sampled transforms for one bone at one time.
		struct SkinningBoneSample
		{
			glm::dmat4 local;   // animated local transform, or static bind transform
			glm::dmat4 global;  // parent chain product
			glm::dmat4 final;   // globalInverse * global * offset

			bool animated = false;

			bool   positionSingle = true;
			int    positionKey0 = -1;
			int    positionKey1 = -1;
			double positionFactor = 0.0;

			bool   rotationSingle = true;
			int    rotationKey0 = -1;
			int    rotationKey1 = -1;
			double rotationFactor = 0.0;

			bool       nearLinear = false; // GLM near-collinear slerp branch
			double     rotationSign = 1.0; // z = rotationSign * y (shortest arc)
			glm::dquat rotationX;          // key0 value
			glm::dquat rotationY;          // key1 value (original, before arc flip)
			glm::dquat rotationZ;          // key1 value after shortest-arc flip
			glm::dquat rotationS;          // interpolated value

			double cosTheta = 1.0;
			double theta = 0.0;
			double sinTheta = 0.0;
			double coefA = 0.0;            // sin((1 - t) * theta)
			double coefB = 0.0;            // sin(t * theta)
		};

		// Everything the reverse pass needs, owned by the tape.
		struct SkinningTapeData
		{
			std::size_t numSamples = 0;
			std::size_t numVertices = 0;
			std::size_t numBones = 0;
			std::size_t numChannels = 0;

			std::vector<glm::dvec3> vertices;
			std::vector<int>        parent;   // indexed by bone, -1 for the root
			std::vector<int>        topo;     // parent-before-child bone order

			glm::dmat4              globalInverse;
			std::vector<glm::dmat4> offsets;  // OffsetMatrix as double

			std::vector<int>         channelOfBone;   // bone -> channel index, else -1
			std::vector<std::size_t> positionKeyCount;
			std::vector<std::size_t> rotationKeyCount;

			// Per bone: (vertex, weight) entries in the original pWeights order.
			std::vector<std::vector<std::pair<int, double> > > weights;

			// numSamples * numBones, sample-major.
			std::vector<SkinningBoneSample> samples;
		};
	}

	class SkinningTape
	{
	public:
		// World-space skinned positions: sample-major, then vertex order.
		std::vector<glm::dvec3> positions;

	private:
		detail::SkinningTapeData m_Data;

		friend bool RecordSkinning(const SkeletalModel& a_Model, const std::vector<double>& a_Seconds, SkinningTape& a_Tape);
		friend bool BackpropSkinning(const SkinningTape& a_Tape, const std::vector<glm::dvec3>& a_Cotangents, SkinningGradient& a_Gradient);
	};

	// Sample the animation at a_Seconds, looping each time by
	// fmod(seconds * TicksPerSecond, Duration).  On success a_Tape owns a
	// self-contained record.  On failure a_Tape is left unchanged.
	extern bool RecordSkinning(const SkeletalModel& a_Model, const std::vector<double>& a_Seconds, SkinningTape& a_Tape);

	// Differentiate sum(cotangent . position) with respect to the animation
	// keys.  a_Cotangents is sample-major, then vertex order (same layout as
	// SkinningTape::positions).  On failure a_Gradient is left unchanged.
	extern bool BackpropSkinning(const SkinningTape& a_Tape, const std::vector<glm::dvec3>& a_Cotangents, SkinningGradient& a_Gradient);
}
