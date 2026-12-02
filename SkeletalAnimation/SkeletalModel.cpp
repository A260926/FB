#include "SkeletalModel.h"

#include "SkinEval.h"

//////////////////////////////////////////////////////////////////////////
// Based on: http://ogldev.atspace.co.uk/www/tutorial38/tutorial38.html //
//////////////////////////////////////////////////////////////////////////

namespace SA
{
	SkeletalModel::SkeletalModel()
			: m_AnimationTime(0.0f)
		{
			Clear();
		}




	SkeletalModel::~SkeletalModel()
		{
			Clear();
		}




	void SkeletalModel::Clear()
		{
			for (unsigned int i = 0; i < m_Meshes.size(); ++i)
			{
				delete[] m_Meshes[i].pVertices;
				delete[] m_Meshes[i].pNormals;
				delete[] m_Meshes[i].pTransformedVertices;
				delete[] m_Meshes[i].pTransformedNormals;
				delete[] m_Meshes[i].pIndices;
			}
			m_Meshes.clear();

			for (unsigned int i = 0; i < m_Skeleton.Bones.size(); ++i)
			{
				delete[] m_Skeleton.Bones[i].pWeights;
				delete[] m_Skeleton.Bones[i].pChildren;
			}
			m_Skeleton.Bones.clear();

			m_Animation.NodeAnimations.clear();
			m_Animation.Duration = 0.0f;
			m_Animation.TicksPerSecond = 0.0f;

			m_GlobalInverseTransform = glm::mat4x4(1);
			m_AnimationTime = 0.0f;
		}




	void SkeletalModel::Update(float a_Dt)
	{
		// Existing looping / delta-time behavior is preserved exactly.
		m_AnimationTime = fmodf(m_AnimationTime + a_Dt * m_Animation.TicksPerSecond, m_Animation.Duration);

		// Shared production evaluation core (double precision with the
		// contract's normalization / shortest-arc SLERP rules).  The
		// continuous SkinSweep query drives the same BuildPalette +
		// SkinMeshPositions path at arbitrary absolute times; playback only
		// casts the double pose back into the historical float storage.
		std::vector<glm::dmat4> palette;
		skineval::BuildPalette(*this, static_cast<double>(m_AnimationTime), palette);

		for (unsigned int boneIndex = 0; boneIndex < m_Skeleton.Bones.size() && boneIndex < palette.size(); ++boneIndex)
		{
			m_Skeleton.Bones[boneIndex].FinalTransformation = skineval::ToFloatMat4(palette[boneIndex]);
		}

		for (unsigned int meshIndex = 0; meshIndex < m_Meshes.size(); ++meshIndex)
		{
			sAnimatedMesh& animMesh = m_Meshes[meshIndex];

			std::vector<glm::dvec3> skinnedPositions;
			std::vector<glm::dvec3> skinnedNormals;
			skineval::SkinMeshPositions(*this, meshIndex, palette, skinnedPositions);
			skineval::SkinMeshNormals(*this, meshIndex, palette, skinnedNormals);

			for (unsigned int vertex = 0; vertex < animMesh.NumVertices; ++vertex)
			{
				animMesh.pTransformedVertices[vertex] =
					glm::vec3(static_cast<float>(skinnedPositions[vertex].x),
					          static_cast<float>(skinnedPositions[vertex].y),
					          static_cast<float>(skinnedPositions[vertex].z));
				animMesh.pTransformedNormals[vertex] =
					glm::vec3(static_cast<float>(skinnedNormals[vertex].x),
					          static_cast<float>(skinnedNormals[vertex].y),
					          static_cast<float>(skinnedNormals[vertex].z));
			}
		}
	}




	const sNodeAnimation* FindNodeAnim(const sAnimation& a_Animation, const std::string& a_NodeName)
	{
		for (unsigned int i = 0; i < a_Animation.NodeAnimations.size(); ++i)
		{
			const sNodeAnimation& NodeAnim = a_Animation.NodeAnimations[i];
			if (NodeAnim.Name == a_NodeName)
			{
				return &NodeAnim;
			}
		}

		return NULL;
	}



	glm::vec3 InterpolateValue(const glm::vec3& a_Start, const glm::vec3& a_End, float a_Factor)
	{
		return glm::lerp(a_Start, a_End, a_Factor);
	}



	glm::quat InterpolateValue(const glm::quat& a_Start, const glm::quat& a_End, float a_Factor)
	{
		return glm::slerp(a_Start, a_End, a_Factor);
	}



	unsigned int Skeleton_FindBoneIndex(const sSkeleton& a_Skeleton, const std::string& a_Name)
	{
		for (unsigned int i = 0; i < a_Skeleton.Bones.size(); ++i)
		{
			if (a_Skeleton.Bones[i].Name == a_Name)
				return i;
		}
		return -1;
	}



	sBone* Skeleton_FindBone(sSkeleton& a_Skeleton, const std::string& a_Name)
	{
		return &a_Skeleton.Bones[Skeleton_FindBoneIndex(a_Skeleton, a_Name)];
	}
}
