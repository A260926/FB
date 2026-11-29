// Tests for SkeletalAnimation/SkinningAdjoint.h.
//
// Four groups are registered with task_cases / task_case_count:
//   forward       - recorded positions match the ordinary Update path.
//   key_gradients - translation/rotation key gradients match an independent
//                   double-precision scalar reference and central differences.
//   shared_chain  - non-commuting parent/child rotations, shared ancestors,
//                   multi-bone weights, both SLERP endpoints, near-collinear,
//                   sign flips, repeated times and wrap-around.
//   lifetime      - record ownership after source release, repeated
//                   back-propagation with different cotangents, and the cost
//                   counters growing with the model rather than per key.

#include "task_support/check.h"
#include "SkeletalAnimation/SkinningAdjoint.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace SA;

namespace
{
	// ---------------------------------------------------------------------
	// A small, fully double-precision reference character and animation.
	// ---------------------------------------------------------------------

	struct RefBone
	{
		std::string Name;
		int         Parent;
		glm::dmat4  Node;
		glm::dmat4  Offset;
	};

	struct RefKeys
	{
		std::vector<std::pair<double, glm::dvec3> > Position;
		std::vector<std::pair<double, glm::dquat> > Rotation;
	};

	struct RefChannel
	{
		std::string Name;
		RefKeys     Keys;
	};

	struct RefModel
	{
		std::vector<RefBone>                 Bones;
		std::vector<int>                     Topo;
		glm::dmat4                           GlobalInverse;
		std::vector<glm::dvec3>              Vertices;
		std::vector<std::vector<std::pair<int, double> > > Weights;
		std::vector<RefChannel>              Channels;
		double                               Duration;
		double                               TicksPerSecond;
	};

	glm::dquat Normalized(double w, double x, double y, double z)
	{
		return glm::normalize(glm::dquat(w, x, y, z));
	}

	glm::dmat4 Rigid(double tx, double ty, double tz, const glm::dquat& a_Rotation)
	{
		return glm::translate(glm::dvec3(tx, ty, tz)) * glm::toMat4(a_Rotation);
	}

	glm::mat4 ToFloat(const glm::dmat4& a_Source)
	{
		glm::mat4 Result;
		for (int Column = 0; Column < 4; ++Column)
		{
			for (int Row = 0; Row < 4; ++Row)
			{
				Result[Column][Row] = static_cast<float>(a_Source[Column][Row]);
			}
		}
		return Result;
	}

	glm::vec3 ToFloat(const glm::dvec3& a_Source)
	{
		return glm::vec3(static_cast<float>(a_Source.x),
		                 static_cast<float>(a_Source.y),
		                 static_cast<float>(a_Source.z));
	}

	glm::quat ToFloat(const glm::dquat& a_Source)
	{
		return glm::quat(static_cast<float>(a_Source.w),
		                 static_cast<float>(a_Source.x),
		                 static_cast<float>(a_Source.y),
		                 static_cast<float>(a_Source.z));
	}

	// Builds a legal SkeletalModel whose bone array is deliberately not in
	// parent-before-child order; the root still occupies slot 0 so the plain
	// Update path can run on the same model.
	void BuildSkeletalModel(const RefModel& a_Reference, SkeletalModel& a_Model)
	{
		const int NumBones = static_cast<int>(a_Reference.Bones.size());

		// Root at slot 0, every other bone stored child-before-parent.
		std::vector<int> Slot(NumBones);
		Slot[0] = 0;
		for (int i = 1; i < NumBones; ++i)
		{
			Slot[i] = NumBones - i;
		}

		sSkeleton& Skeleton = a_Model.GetSkeleton();
		Skeleton.Bones.resize(NumBones);

		for (int i = 0; i < NumBones; ++i)
		{
			const RefBone& Source = a_Reference.Bones[i];
			sBone& Bone = Skeleton.Bones[Slot[i]];
			Bone.Name = Source.Name;
			Bone.NodeTransform = ToFloat(Source.Node);
			Bone.OffsetMatrix = ToFloat(Source.Offset);
			Bone.FinalTransformation = glm::mat4(1);
			Bone.NumChildren = 0;
			Bone.pChildren = NULL;
			Bone.NumWeights = 0;
			Bone.pWeights = NULL;
		}

		for (int i = 0; i < NumBones; ++i)
		{
			for (int Child = 0; Child < NumBones; ++Child)
			{
				if (a_Reference.Bones[Child].Parent != i)
				{
					continue;
				}
				sBone& Parent = Skeleton.Bones[Slot[i]];
				unsigned int* Children = new unsigned int[Parent.NumChildren + 1];
				for (unsigned int k = 0; k < Parent.NumChildren; ++k)
				{
					Children[k] = Parent.pChildren[k];
				}
				Children[Parent.NumChildren] = static_cast<unsigned int>(Slot[Child]);
				delete[] Parent.pChildren;
				Parent.pChildren = Children;
				++Parent.NumChildren;
			}
		}

		for (std::size_t Vertex = 0; Vertex < a_Reference.Weights.size(); ++Vertex)
		{
			for (std::size_t k = 0; k < a_Reference.Weights[Vertex].size(); ++k)
			{
				const int Bone = a_Reference.Weights[Vertex][k].first;
				const double Weight = a_Reference.Weights[Vertex][k].second;
				sBone& Target = Skeleton.Bones[Slot[Bone]];
				sWeight* Weights = new sWeight[Target.NumWeights + 1];
				for (unsigned int m = 0; m < Target.NumWeights; ++m)
				{
					Weights[m] = Target.pWeights[m];
				}
				Weights[Target.NumWeights].VertexID = static_cast<unsigned int>(Vertex);
				Weights[Target.NumWeights].Weight = static_cast<float>(Weight);
				delete[] Target.pWeights;
				Target.pWeights = Weights;
				++Target.NumWeights;
			}
		}

		sAnimatedMesh Mesh = {};
		Mesh.NumVertices = static_cast<unsigned int>(a_Reference.Vertices.size());
		Mesh.pVertices = new glm::vec3[Mesh.NumVertices];
		Mesh.pNormals = new glm::vec3[Mesh.NumVertices];
		Mesh.pTransformedVertices = new glm::vec3[Mesh.NumVertices];
		Mesh.pTransformedNormals = new glm::vec3[Mesh.NumVertices];
		for (unsigned int v = 0; v < Mesh.NumVertices; ++v)
		{
			Mesh.pVertices[v] = ToFloat(a_Reference.Vertices[v]);
			Mesh.pNormals[v] = glm::vec3(0.0f, 1.0f, 0.0f);
		}
		a_Model.AddMesh(Mesh);
		a_Model.SetGlobalInverseTransform(ToFloat(a_Reference.GlobalInverse));

		sAnimation& Animation = a_Model.GetAnimation();
		Animation.Duration = static_cast<float>(a_Reference.Duration);
		Animation.TicksPerSecond = static_cast<float>(a_Reference.TicksPerSecond);
		for (std::size_t c = 0; c < a_Reference.Channels.size(); ++c)
		{
			const RefChannel& Source = a_Reference.Channels[c];
			sNodeAnimation Channel;
			Channel.Name = Source.Name;
			for (std::size_t k = 0; k < Source.Keys.Position.size(); ++k)
			{
				sNodeAnimationKey<glm::vec3> Key;
				Key.Time = static_cast<float>(Source.Keys.Position[k].first);
				Key.Value = ToFloat(Source.Keys.Position[k].second);
				Channel.PositionKeys.push_back(Key);
			}
			for (std::size_t k = 0; k < Source.Keys.Rotation.size(); ++k)
			{
				sNodeAnimationKey<glm::quat> Key;
				Key.Time = static_cast<float>(Source.Keys.Rotation[k].first);
				Key.Value = ToFloat(Source.Keys.Rotation[k].second);
				Channel.RotationKeys.push_back(Key);
			}
			Animation.NodeAnimations.push_back(Channel);
		}
	}

	// ---------------------------------------------------------------------
	// Independent double-precision forward, following the same rules.
	// ---------------------------------------------------------------------

	double SampleFactor(double a_Time, double a_Start, double a_End)
	{
		return (a_Time - a_Start) / (a_End - a_Start);
	}

	int FindInterval(const std::vector<double>& a_Times, double a_Time)
	{
		for (std::size_t i = 0; i + 1 < a_Times.size(); ++i)
		{
			if (a_Time < a_Times[i + 1])
			{
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	glm::dquat ReferenceSlerp(const glm::dquat& a_X, const glm::dquat& a_Y, double a_Factor)
	{
		glm::dquat Z = a_Y;
		double CosTheta = glm::dot(a_X, a_Y);
		if (CosTheta < 0.0)
		{
			Z = -a_Y;
			CosTheta = -CosTheta;
		}
		const double Epsilon = 1.1920928955078125e-7;
		if (CosTheta > 1.0 - Epsilon)
		{
			return glm::dquat(a_X.w + a_Factor * (Z.w - a_X.w),
			                  a_X.x + a_Factor * (Z.x - a_X.x),
			                  a_X.y + a_Factor * (Z.y - a_X.y),
			                  a_X.z + a_Factor * (Z.z - a_X.z));
		}
		const double Angle = std::acos(CosTheta);
		const double Denominator = std::sin(Angle);
		return (std::sin((1.0 - a_Factor) * Angle) * a_X + std::sin(a_Factor * Angle) * Z) / Denominator;
	}

	std::vector<glm::dvec3> ReferenceForward(const RefModel& a_Reference, const std::vector<double>& a_Seconds)
	{
		const int NumBones = static_cast<int>(a_Reference.Bones.size());
		const int NumVertices = static_cast<int>(a_Reference.Vertices.size());
		const int NumSamples = static_cast<int>(a_Seconds.size());

		std::vector<glm::dvec3> Positions(NumSamples * NumVertices, glm::dvec3(0.0));

		for (int s = 0; s < NumSamples; ++s)
		{
			const double Time = std::fmod(a_Seconds[s] * a_Reference.TicksPerSecond, a_Reference.Duration);

			std::vector<glm::dmat4> Global(NumBones), Final(NumBones);
			for (std::size_t t = 0; t < a_Reference.Topo.size(); ++t)
			{
				const int Bone = a_Reference.Topo[t];
				const RefBone& BoneData = a_Reference.Bones[Bone];
				glm::dmat4 Local = BoneData.Node;

				for (std::size_t c = 0; c < a_Reference.Channels.size(); ++c)
				{
					const RefChannel& Channel = a_Reference.Channels[c];
					if (Channel.Name != BoneData.Name)
					{
						continue;
					}

					glm::dvec3 Translation;
					if (Channel.Keys.Position.size() == 1)
					{
						Translation = Channel.Keys.Position[0].second;
					}
					else
					{
						std::vector<double> Times;
						for (std::size_t k = 0; k < Channel.Keys.Position.size(); ++k)
						{
							Times.push_back(Channel.Keys.Position[k].first);
						}
						int Index = FindInterval(Times, Time);
						if (Index < 0)
						{
							Index = 0;
						}
						const double Factor = SampleFactor(Time,
							Channel.Keys.Position[Index].first,
							Channel.Keys.Position[Index + 1].first);
						Translation = Channel.Keys.Position[Index].second +
							Factor * (Channel.Keys.Position[Index + 1].second - Channel.Keys.Position[Index].second);
					}

					glm::dquat Rotation;
					if (Channel.Keys.Rotation.size() == 1)
					{
						Rotation = Channel.Keys.Rotation[0].second;
					}
					else
					{
						std::vector<double> Times;
						for (std::size_t k = 0; k < Channel.Keys.Rotation.size(); ++k)
						{
							Times.push_back(Channel.Keys.Rotation[k].first);
						}
						int Index = FindInterval(Times, Time);
						if (Index < 0)
						{
							Index = 0;
						}
						const double Factor = SampleFactor(Time,
							Channel.Keys.Rotation[Index].first,
							Channel.Keys.Rotation[Index + 1].first);
						Rotation = ReferenceSlerp(Channel.Keys.Rotation[Index].second,
							Channel.Keys.Rotation[Index + 1].second, Factor);
					}

					Local = glm::translate(Translation) * glm::toMat4(Rotation);
				}

				Global[Bone] = (BoneData.Parent < 0) ? Local : Global[BoneData.Parent] * Local;
				Final[Bone] = a_Reference.GlobalInverse * Global[Bone] * BoneData.Offset;
			}

			for (int v = 0; v < NumVertices; ++v)
			{
				for (std::size_t k = 0; k < a_Reference.Weights[v].size(); ++k)
				{
					const int Bone = a_Reference.Weights[v][k].first;
					const double Weight = a_Reference.Weights[v][k].second;
					const glm::dvec4 Result = Final[Bone] * glm::dvec4(a_Reference.Vertices[v], 1.0);
					Positions[s * NumVertices + v] += Weight * glm::dvec3(Result.x, Result.y, Result.z);
				}
			}
		}

		return Positions;
	}

	// Central difference of sum(cotangent . position) in double precision.
	double ReferenceLoss(const RefModel& a_Reference, const std::vector<double>& a_Seconds,
	                     const std::vector<glm::dvec3>& a_Cotangents)
	{
		const std::vector<glm::dvec3> Positions = ReferenceForward(a_Reference, a_Seconds);
		double Loss = 0.0;
		for (std::size_t i = 0; i < Positions.size(); ++i)
		{
			Loss += glm::dot(a_Cotangents[i], Positions[i]);
		}
		return Loss;
	}

	glm::dquat ExpOf(double a_Length, const glm::dvec3& a_Axis)
	{
		const double Half = 0.5 * a_Length;
		const double S = std::sin(Half);
		return glm::dquat(std::cos(Half), S * a_Axis.x, S * a_Axis.y, S * a_Axis.z);
	}

	// ---------------------------------------------------------------------
	// A varied, legal reference character.
	// ---------------------------------------------------------------------

	RefModel MakeReference()
	{
		RefModel Model;

		Model.Bones.resize(6);
		// 0 root, 1 arm (child root), 2 leg (child root, static), 3 hand
		// (child arm), 4 finger (child hand), 5 foot (child leg).
		// Non-commuting rotations and non-unit inverse bind / globalInverse.
		Model.Bones[0].Name = "root"; Model.Bones[0].Parent = -1;
		Model.Bones[1].Name = "arm"; Model.Bones[1].Parent = 0;
		Model.Bones[2].Name = "leg"; Model.Bones[2].Parent = 0;
		Model.Bones[3].Name = "hand"; Model.Bones[3].Parent = 1;
		Model.Bones[4].Name = "finger"; Model.Bones[4].Parent = 3;
		Model.Bones[5].Name = "foot"; Model.Bones[5].Parent = 2;

		Model.Bones[0].Node = Rigid(0.3, -0.2, 0.5, Normalized(0.7, 0.1, 0.2, -0.3));
		Model.Bones[0].Offset = Rigid(-0.1, 0.2, 0.05, Normalized(0.9, -0.1, 0.2, 0.1));
		Model.Bones[1].Node = Rigid(0.1, 0.4, -0.1, Normalized(0.5, -0.4, 0.3, 0.2));
		Model.Bones[1].Offset = Rigid(0.15, -0.1, 0.2, Normalized(0.7, 0.2, 0.1, -0.2));
		Model.Bones[2].Node = Rigid(-0.2, 0.1, 0.3, Normalized(0.6, 0.3, -0.2, 0.4));
		Model.Bones[2].Offset = Rigid(0.05, 0.1, -0.2, Normalized(0.8, -0.2, 0.3, 0.1));
		Model.Bones[3].Node = Rigid(0.2, 0.0, -0.4, Normalized(0.8, 0.2, -0.3, 0.4));
		Model.Bones[3].Offset = Rigid(-0.05, 0.2, 0.1, Normalized(0.6, 0.1, -0.3, 0.2));
		Model.Bones[4].Node = Rigid(-0.1, 0.2, 0.15, Normalized(0.4, 0.5, 0.1, 0.6));
		Model.Bones[4].Offset = Rigid(-0.2, 0.05, 0.1, Normalized(0.5, 0.1, 0.4, 0.3));
		Model.Bones[5].Node = Rigid(0.05, -0.3, 0.2, Normalized(0.9, 0.1, 0.3, -0.2));
		Model.Bones[5].Offset = Rigid(0.1, -0.1, 0.05, Normalized(0.7, 0.3, 0.2, -0.1));

		Model.GlobalInverse = Rigid(0.05, -0.03, 0.02, Normalized(0.8, 0.1, -0.2, 0.3));

		Model.Vertices.push_back(glm::dvec3(1.0, 0.3, -0.4));
		Model.Vertices.push_back(glm::dvec3(-0.5, 0.8, 0.2));
		Model.Vertices.push_back(glm::dvec3(0.4, -0.6, 1.1));
		Model.Vertices.push_back(glm::dvec3(0.2, 0.2, 0.2));
		Model.Vertices.push_back(glm::dvec3(-0.3, 0.6, -0.7));

		Model.Weights.resize(5);
		Model.Weights[0].push_back(std::make_pair(0, 0.3));
		Model.Weights[0].push_back(std::make_pair(1, 0.5));
		Model.Weights[0].push_back(std::make_pair(2, 0.2));
		Model.Weights[1].push_back(std::make_pair(1, 0.6));
		Model.Weights[1].push_back(std::make_pair(3, 0.4));
		Model.Weights[2].push_back(std::make_pair(2, 0.5));
		Model.Weights[2].push_back(std::make_pair(5, 0.5));
		Model.Weights[3].push_back(std::make_pair(0, 1.0));
		Model.Weights[4].push_back(std::make_pair(3, 0.25));
		Model.Weights[4].push_back(std::make_pair(4, 0.75));

		Model.Duration = 2.0;
		Model.TicksPerSecond = 1.5;

		// Channels at deliberately different key times; "leg" is static
		// (no channel) and "foot" hangs off it.
		RefChannel Root;
		Root.Name = "root";
		Root.Keys.Position.push_back(std::make_pair(0.0, glm::dvec3(0.1, 0.2, -0.1)));
		Root.Keys.Position.push_back(std::make_pair(0.7, glm::dvec3(-0.2, 0.4, 0.3)));
		Root.Keys.Position.push_back(std::make_pair(2.0, glm::dvec3(0.5, -0.1, 0.2)));
		Root.Keys.Rotation.push_back(std::make_pair(0.0, Normalized(0.9, 0.1, 0.2, 0.0)));
		Root.Keys.Rotation.push_back(std::make_pair(0.7, Normalized(0.3, 0.8, -0.2, 0.1)));
		Root.Keys.Rotation.push_back(std::make_pair(2.0, Normalized(0.7, -0.1, 0.2, 0.5)));

		RefChannel Arm;
		Arm.Name = "arm";
		Arm.Keys.Position.push_back(std::make_pair(0.0, glm::dvec3(-0.1, 0.0, 0.2)));
		Arm.Keys.Position.push_back(std::make_pair(1.1, glm::dvec3(0.2, 0.3, -0.1)));
		Arm.Keys.Position.push_back(std::make_pair(2.0, glm::dvec3(0.0, 0.2, 0.1)));
		Arm.Keys.Rotation.push_back(std::make_pair(0.0, Normalized(0.5, 0.5, 0.5, 0.5)));
		Arm.Keys.Rotation.push_back(std::make_pair(1.3, Normalized(0.2, 0.7, 0.1, 0.3)));
		Arm.Keys.Rotation.push_back(std::make_pair(2.0, Normalized(0.8, 0.2, 0.1, 0.3)));

		RefChannel Hand;
		Hand.Name = "hand";
		Hand.Keys.Position.push_back(std::make_pair(0.0, glm::dvec3(0.0, 0.0, 0.0)));
		Hand.Keys.Position.push_back(std::make_pair(2.0, glm::dvec3(0.1, -0.2, 0.3)));
		Hand.Keys.Rotation.push_back(std::make_pair(0.0, Normalized(0.7, 0.2, 0.2, 0.2)));
		Hand.Keys.Rotation.push_back(std::make_pair(2.0, Normalized(0.4, -0.5, 0.3, 0.6)));

		RefChannel Finger;
		Finger.Name = "finger";
		Finger.Keys.Position.push_back(std::make_pair(0.0, glm::dvec3(0.0, 0.05, 0.0)));
		Finger.Keys.Rotation.push_back(std::make_pair(0.0, Normalized(0.6, 0.2, -0.4, 0.3)));

		RefChannel Foot;
		Foot.Name = "foot";
		Foot.Keys.Position.push_back(std::make_pair(0.0, glm::dvec3(0.03, -0.02, 0.01)));
		Foot.Keys.Rotation.push_back(std::make_pair(0.0, Normalized(0.75, -0.15, 0.25, 0.35)));

		Model.Channels.push_back(Root);
		Model.Channels.push_back(Arm);
		Model.Channels.push_back(Hand);
		Model.Channels.push_back(Finger);
		Model.Channels.push_back(Foot);

		Model.Topo.push_back(0);
		Model.Topo.push_back(1);
		Model.Topo.push_back(3);
		Model.Topo.push_back(4);
		Model.Topo.push_back(2);
		Model.Topo.push_back(5);

		return Model;
	}

	std::vector<glm::dvec3> MakeCotangents(int a_NumVertices)
	{
		std::vector<glm::dvec3> Cotangents;
		Cotangents.push_back(glm::dvec3(0.3, -0.2, 0.5));
		Cotangents.push_back(glm::dvec3(-0.1, 0.4, 0.2));
		Cotangents.push_back(glm::dvec3(0.6, 0.1, -0.3));
		Cotangents.push_back(glm::dvec3(0.05, -0.2, 0.1));
		Cotangents.push_back(glm::dvec3(-0.4, 0.3, 0.2));
		std::vector<glm::dvec3> Result;
		for (int i = 0; i < a_NumVertices; ++i)
		{
			Result.push_back(Cotangents[i % Cotangents.size()]);
		}
		return Result;
	}

	std::vector<glm::dvec3> RepeatPerSample(const std::vector<glm::dvec3>& a_PerVertex, int a_NumSamples)
	{
		std::vector<glm::dvec3> Result;
		for (int s = 0; s < a_NumSamples; ++s)
		{
			for (std::size_t v = 0; v < a_PerVertex.size(); ++v)
			{
				Result.push_back(a_PerVertex[v]);
			}
		}
		return Result;
	}

	// Copies the key values from the SA model back into the double reference.
	void SyncReferenceKeys(RefModel& a_Reference, const SkeletalModel& a_Model)
	{
		const sAnimation& Animation = a_Model.GetAnimation();
		for (std::size_t c = 0; c < a_Reference.Channels.size(); ++c)
		{
			const sNodeAnimation& Channel = Animation.NodeAnimations[c];
			for (std::size_t k = 0; k < Channel.PositionKeys.size(); ++k)
			{
				a_Reference.Channels[c].Keys.Position[k].second =
					glm::dvec3(Channel.PositionKeys[k].Value.x,
					           Channel.PositionKeys[k].Value.y,
					           Channel.PositionKeys[k].Value.z);
			}
			for (std::size_t k = 0; k < Channel.RotationKeys.size(); ++k)
			{
				a_Reference.Channels[c].Keys.Rotation[k].second =
					glm::dquat(Channel.RotationKeys[k].Value.w,
					           Channel.RotationKeys[k].Value.x,
					           Channel.RotationKeys[k].Value.y,
					           Channel.RotationKeys[k].Value.z);
			}
		}
	}

	bool Near(double a_A, double a_B, double a_Absolute, double a_Relative)
	{
		const double Difference = std::fabs(a_A - a_B);
		return Difference <= a_Absolute + a_Relative * std::fabs(a_B);
	}

	bool NearVector(const glm::dvec3& a_A, const glm::dvec3& a_B, double a_Absolute, double a_Relative)
	{
		return Near(a_A.x, a_B.x, a_Absolute, a_Relative) &&
		       Near(a_A.y, a_B.y, a_Absolute, a_Relative) &&
		       Near(a_A.z, a_B.z, a_Absolute, a_Relative);
	}

	// Central difference of one key component in double precision.  Two step
	// sizes are used; the caller checks both against the analytic gradient.
	double CentralDifference(RefModel& a_Reference, const std::vector<double>& a_Seconds,
	                         const std::vector<glm::dvec3>& a_Cotangents,
	                         int a_Channel, int a_Key, int a_Component, bool a_IsRotation,
	                         double a_Step)
	{
		const double H = a_Step;

		RefModel Plus = a_Reference;
		RefModel Minus = a_Reference;
		glm::dvec3 Axis(0.0);
		Axis[a_Component] = 1.0;

		if (a_IsRotation)
		{
			const glm::dquat Base = a_Reference.Channels[a_Channel].Keys.Rotation[a_Key].second;
			Plus.Channels[a_Channel].Keys.Rotation[a_Key].second = Base * ExpOf(H, Axis);
			Minus.Channels[a_Channel].Keys.Rotation[a_Key].second = Base * ExpOf(-H, Axis);
		}
		else
		{
			Plus.Channels[a_Channel].Keys.Position[a_Key].second[a_Component] += H;
			Minus.Channels[a_Channel].Keys.Position[a_Key].second[a_Component] -= H;
		}

		const double LossPlus = ReferenceLoss(Plus, a_Seconds, a_Cotangents);
		const double LossMinus = ReferenceLoss(Minus, a_Seconds, a_Cotangents);
		return (LossPlus - LossMinus) / (2.0 * H);
	}

	// ---------------------------------------------------------------------
	// Cases.
	// ---------------------------------------------------------------------

	int ForwardMatchesUpdate()
	{
		const RefModel Reference = MakeReference();
		SkeletalModel Model;
		BuildSkeletalModel(Reference, Model);

		// Legal input: 1..64 finite times in [0, 30], repeats and disorder allowed.
		const double RawTimes[] = { 0.0, 0.31, 0.83, 1.27, 2.9, 0.31, 12.0 };
		const std::vector<double> Seconds(RawTimes, RawTimes + sizeof(RawTimes) / sizeof(RawTimes[0]));

		SkinningTape Tape;
		TASK_CHECK(RecordSkinning(Model, Seconds, Tape));

		const int NumVertices = static_cast<int>(Reference.Vertices.size());
		TASK_CHECK(static_cast<int>(Tape.positions.size()) == static_cast<int>(Seconds.size()) * NumVertices);

		// (a) The recorded positions match the ordinary single-mesh Update path.
		for (std::size_t s = 0; s < Seconds.size(); ++s)
		{
			SkeletalModel Copy;
			BuildSkeletalModel(Reference, Copy);
			Copy.Update(static_cast<float>(Seconds[s]));
			for (int v = 0; v < NumVertices; ++v)
			{
				const glm::dvec3 Updated(Copy.GetMesh(0).pTransformedVertices[v].x,
				                         Copy.GetMesh(0).pTransformedVertices[v].y,
				                         Copy.GetMesh(0).pTransformedVertices[v].z);
				TASK_CHECK(glm::length(Updated - Tape.positions[s * NumVertices + v]) <= 2e-5);
			}
		}

		// (b) And with the independent double reference (the same sampling rules).
		const std::vector<glm::dvec3> Expected = ReferenceForward(Reference, Seconds);
		for (std::size_t i = 0; i < Expected.size(); ++i)
		{
			TASK_CHECK(glm::length(Expected[i] - Tape.positions[i]) <= 2e-5);
		}

		// (c) Recording does not advance the source animation time or pose.
		Model.Update(0.0f);
		for (int v = 0; v < NumVertices; ++v)
		{
			const glm::dvec3 Before(Model.GetMesh(0).pTransformedVertices[v].x,
			                        Model.GetMesh(0).pTransformedVertices[v].y,
			                        Model.GetMesh(0).pTransformedVertices[v].z);
			TASK_CHECK(glm::length(Before - Tape.positions[v]) <= 2e-5);
		}

		// (d) Out-of-range times and malformed input fail without touching the tape.
		SkinningTape Untouched;
		RecordSkinning(Model, { 0.5 }, Untouched);
		const std::vector<glm::dvec3> SavedPositions = Untouched.positions;
		TASK_CHECK(!RecordSkinning(Model, std::vector<double>(), Untouched));
		TASK_CHECK(!RecordSkinning(Model, { -0.1 }, Untouched));
		TASK_CHECK(!RecordSkinning(Model, { 30.0001 }, Untouched));
		TASK_CHECK(!RecordSkinning(Model, { std::numeric_limits<double>::quiet_NaN() }, Untouched));
		std::vector<double> TooMany(65, 0.0);
		TASK_CHECK(!RecordSkinning(Model, TooMany, Untouched));
		TASK_CHECK(Untouched.positions.size() == SavedPositions.size());
		for (std::size_t i = 0; i < SavedPositions.size(); ++i)
		{
			TASK_CHECK(glm::length(Untouched.positions[i] - SavedPositions[i]) == 0.0);
		}

		// (e) Structurally invalid characters are rejected, and the tape is kept.
		{
			// Non-unit rotation key.
			SkeletalModel Bad;
			BuildSkeletalModel(Reference, Bad);
			Bad.GetAnimation().NodeAnimations[0].RotationKeys[0].Value = glm::quat(2.0f, 0.0f, 0.0f, 0.0f);
			TASK_CHECK(!RecordSkinning(Bad, { 0.5 }, Untouched));
		}
		{
			// Channel name that does not match any bone.
			SkeletalModel Bad;
			BuildSkeletalModel(Reference, Bad);
			Bad.GetAnimation().NodeAnimations[0].Name = "missing";
			TASK_CHECK(!RecordSkinning(Bad, { 0.5 }, Untouched));
		}
		{
			// Weights that do not sum to one.
			SkeletalModel Bad;
			BuildSkeletalModel(Reference, Bad);
			Bad.GetSkeleton().Bones[0].pWeights[0].Weight += 0.5f; // root -> vertex 3
			TASK_CHECK(!RecordSkinning(Bad, { 0.5 }, Untouched));
		}
		{
			// Duplicate bone names.
			SkeletalModel Bad;
			BuildSkeletalModel(Reference, Bad);
			Bad.GetSkeleton().Bones[1].Name = Bad.GetSkeleton().Bones[0].Name;
			TASK_CHECK(!RecordSkinning(Bad, { 0.5 }, Untouched));
		}
		{
			// Non-positive duration.
			SkeletalModel Bad;
			BuildSkeletalModel(Reference, Bad);
			Bad.GetAnimation().Duration = 0.0f;
			TASK_CHECK(!RecordSkinning(Bad, { 0.5 }, Untouched));
		}
		TASK_CHECK(Untouched.positions.size() == SavedPositions.size());

		return 0;
	}

	int KeyGradients()
	{
		RefModel Reference = MakeReference();
		SkeletalModel Model;
		BuildSkeletalModel(Reference, Model);

		const double RawTimes[] = { 0.0, 0.31, 0.83, 1.27, 2.9 };
		const std::vector<double> Seconds(RawTimes, RawTimes + sizeof(RawTimes) / sizeof(RawTimes[0]));
		const std::vector<glm::dvec3> PerVertex = MakeCotangents(static_cast<int>(Reference.Vertices.size()));
		const std::vector<glm::dvec3> Cotangents = RepeatPerSample(PerVertex, static_cast<int>(Seconds.size()));

		SkinningTape Tape;
		TASK_CHECK(RecordSkinning(Model, Seconds, Tape));

		SkinningGradient Gradient;
		TASK_CHECK(BackpropSkinning(Tape, Cotangents, Gradient));

		const sAnimation& Animation = Model.GetAnimation();
		TASK_CHECK(Gradient.channels.size() == Animation.NodeAnimations.size());

		// Two central-difference step sizes; both must agree with the analytic
		// gradient to 2e-5 absolute plus 2e-5 relative.
		const double Steps[] = { 1e-5, 1e-6 };

		double Worst = 0.0;
		for (std::size_t c = 0; c < Animation.NodeAnimations.size(); ++c)
		{
			const sNodeAnimation& Channel = Animation.NodeAnimations[c];
			TASK_CHECK(Gradient.channels[c].positionKeys.size() == Channel.PositionKeys.size());
			TASK_CHECK(Gradient.channels[c].rotationKeys.size() == Channel.RotationKeys.size());

			for (std::size_t k = 0; k < Channel.PositionKeys.size(); ++k)
			{
				for (int d = 0; d < 3; ++d)
				{
					const double Actual = Gradient.channels[c].positionKeys[k][d];
					for (int s = 0; s < 2; ++s)
					{
						const double Expected = CentralDifference(Reference, Seconds, Cotangents,
							static_cast<int>(c), static_cast<int>(k), d, false, Steps[s]);
						Worst = std::max(Worst, std::fabs(Expected - Actual) / (2e-5 + 2e-5 * std::fabs(Expected)));
						TASK_CHECK(Near(Actual, Expected, 2e-5, 2e-5));
					}
				}
			}

			for (std::size_t k = 0; k < Channel.RotationKeys.size(); ++k)
			{
				for (int d = 0; d < 3; ++d)
				{
					const double Actual = Gradient.channels[c].rotationKeys[k][d];
					for (int s = 0; s < 2; ++s)
					{
						const double Expected = CentralDifference(Reference, Seconds, Cotangents,
							static_cast<int>(c), static_cast<int>(k), d, true, Steps[s]);
						Worst = std::max(Worst, std::fabs(Expected - Actual) / (2e-5 + 2e-5 * std::fabs(Expected)));
						TASK_CHECK(Near(Actual, Expected, 2e-5, 2e-5));
					}
				}
			}
		}
		TASK_CHECK(Worst < 1.0);

		// Single-key channels keep their key and get the derivative at that key,
		// so the shape of every channel matches the animation exactly.
		for (std::size_t c = 0; c < Animation.NodeAnimations.size(); ++c)
		{
			TASK_CHECK(Gradient.channels[c].positionKeys.size() == Animation.NodeAnimations[c].PositionKeys.size());
			TASK_CHECK(Gradient.channels[c].rotationKeys.size() == Animation.NodeAnimations[c].RotationKeys.size());
		}

		return 0;
	}

	int SharedChain()
	{
		RefModel Reference = MakeReference();
		SkeletalModel Model;
		BuildSkeletalModel(Reference, Model);

		// Times chosen to straddle key boundaries, land exactly on an internal
		// key, repeat a time, and wrap past the duration.
		const double RawTimes[] = { 0.0, 0.7, 1.1, 0.83, 2.9, 0.83, 6.0 };
		const std::vector<double> Seconds(RawTimes, RawTimes + sizeof(RawTimes) / sizeof(RawTimes[0]));
		const std::vector<glm::dvec3> PerVertex = MakeCotangents(static_cast<int>(Reference.Vertices.size()));
		const std::vector<glm::dvec3> Cotangents = RepeatPerSample(PerVertex, static_cast<int>(Seconds.size()));

		SkinningTape Tape;
		TASK_CHECK(RecordSkinning(Model, Seconds, Tape));

		SkinningGradient Base;
		TASK_CHECK(BackpropSkinning(Tape, Cotangents, Base));

		// Both endpoints of a SLERP segment receive gradient: a sample strictly
		// inside the first root rotation interval has non-zero bars at keys 0 and 1.
		{
			SkeletalModel Probe;
			BuildSkeletalModel(Reference, Probe);
			SkinningTape ProbeTape;
			TASK_CHECK(RecordSkinning(Probe, { 0.35 }, ProbeTape));
			SkinningGradient ProbeGradient;
			TASK_CHECK(BackpropSkinning(ProbeTape, RepeatPerSample(PerVertex, 1), ProbeGradient));
			TASK_CHECK(glm::length(ProbeGradient.channels[0].rotationKeys[0]) > 1e-9);
			TASK_CHECK(glm::length(ProbeGradient.channels[0].rotationKeys[1]) > 1e-9);
			TASK_CHECK(glm::length(ProbeGradient.channels[0].positionKeys[0]) > 1e-9);
			TASK_CHECK(glm::length(ProbeGradient.channels[0].positionKeys[1]) > 1e-9);
			// The last key of this 3-key channel is not used by this sample.
			TASK_CHECK(glm::length(ProbeGradient.channels[0].rotationKeys[2]) == 0.0);
			TASK_CHECK(glm::length(ProbeGradient.channels[0].positionKeys[2]) == 0.0);
		}

		// Exactly on an internal key selects the right-hand interval.  The root
		// rotation keys sit at 0, 0.7 and 2.0; sampling at exactly 0.7 must use
		// [0.7, 2.0], so key 0 receives no gradient from that sample while keys
		// 1 and 2 do.
		{
			SkeletalModel Probe;
			BuildSkeletalModel(Reference, Probe);
			SkinningTape ProbeTape;
			TASK_CHECK(RecordSkinning(Probe, { 0.7 }, ProbeTape));
			SkinningGradient ProbeGradient;
			TASK_CHECK(BackpropSkinning(ProbeTape, RepeatPerSample(PerVertex, 1), ProbeGradient));
			TASK_CHECK(glm::length(ProbeGradient.channels[0].rotationKeys[0]) == 0.0);
			TASK_CHECK(glm::length(ProbeGradient.channels[0].rotationKeys[1]) > 1e-9);
			TASK_CHECK(glm::length(ProbeGradient.channels[0].rotationKeys[2]) > 1e-9);
		}

		// A static bone with no channel ("leg") has no gradients anywhere; its
		// animated descendant ("foot") still contributes.
		TASK_CHECK(glm::length(Base.channels[4].rotationKeys[0]) > 1e-9);

		// Negating a source key leaves the geometry and the rotation gradients
		// unchanged (shortest arc), while the recorded forward positions match.
		{
			RefModel Negated = Reference;
			Negated.Channels[0].Keys.Rotation[1].second = -Negated.Channels[0].Keys.Rotation[1].second;
			Negated.Channels[1].Keys.Rotation[2].second = -Negated.Channels[1].Keys.Rotation[2].second;

			SkeletalModel NegatedModel;
			BuildSkeletalModel(Negated, NegatedModel);
			SkinningTape NegatedTape;
			TASK_CHECK(RecordSkinning(NegatedModel, Seconds, NegatedTape));
			TASK_CHECK(NegatedTape.positions.size() == Tape.positions.size());
			for (std::size_t i = 0; i < Tape.positions.size(); ++i)
			{
				TASK_CHECK(glm::length(NegatedTape.positions[i] - Tape.positions[i]) <= 2e-5);
			}

			SkinningGradient NegatedGradient;
			TASK_CHECK(BackpropSkinning(NegatedTape, Cotangents, NegatedGradient));
			for (std::size_t c = 0; c < Base.channels.size(); ++c)
			{
				TASK_CHECK(NegatedGradient.channels[c].rotationKeys.size() == Base.channels[c].rotationKeys.size());
				for (std::size_t k = 0; k < Base.channels[c].rotationKeys.size(); ++k)
				{
					TASK_CHECK(NearVector(NegatedGradient.channels[c].rotationKeys[k],
						Base.channels[c].rotationKeys[k], 2e-5, 2e-5));
				}
			}
		}

		// Near-collinear SLERP branch: make the root's second rotation key almost
		// equal to the first, sample inside that interval, and compare to
		// central differences (which automatically take the same branch).
		{
			RefModel Collinear = Reference;
			const glm::dquat First = Collinear.Channels[0].Keys.Rotation[0].second;
			Collinear.Channels[0].Keys.Rotation[1].second =
				glm::normalize(First + glm::dquat(0.0, 1e-6, 0.0, 0.0));

			SkeletalModel CollinearModel;
			BuildSkeletalModel(Collinear, CollinearModel);
			const std::vector<double> CollinearSeconds = { 0.2, 0.5 };
			const std::vector<glm::dvec3> CollinearCotangents =
				RepeatPerSample(PerVertex, static_cast<int>(CollinearSeconds.size()));

			SkinningTape CollinearTape;
			TASK_CHECK(RecordSkinning(CollinearModel, CollinearSeconds, CollinearTape));
			SkinningGradient CollinearGradient;
			TASK_CHECK(BackpropSkinning(CollinearTape, CollinearCotangents, CollinearGradient));

			for (int d = 0; d < 3; ++d)
			{
				for (int s = 0; s < 2; ++s)
				{
					const double Step = (s == 0) ? 1e-5 : 1e-6;
					const double Expected = CentralDifference(Collinear, CollinearSeconds, CollinearCotangents,
						0, 1, d, true, Step);
					TASK_CHECK(Near(CollinearGradient.channels[0].rotationKeys[1][d], Expected, 2e-5, 2e-5));
				}
			}
		}

		// Linear superposition across vertices: two cotangent fields add exactly.
		{
			std::vector<glm::dvec3> Other;
			for (std::size_t i = 0; i < Cotangents.size(); ++i)
			{
				Other.push_back(glm::dvec3(-0.2, 0.5, 0.1));
			}
			std::vector<glm::dvec3> Summed;
			for (std::size_t i = 0; i < Cotangents.size(); ++i)
			{
				Summed.push_back(Cotangents[i] + Other[i]);
			}

			SkinningGradient OtherGradient;
			SkinningGradient SummedGradient;
			TASK_CHECK(BackpropSkinning(Tape, Other, OtherGradient));
			TASK_CHECK(BackpropSkinning(Tape, Summed, SummedGradient));
			for (std::size_t c = 0; c < Base.channels.size(); ++c)
			{
				for (std::size_t k = 0; k < Base.channels[c].positionKeys.size(); ++k)
				{
					TASK_CHECK(NearVector(SummedGradient.channels[c].positionKeys[k],
						Base.channels[c].positionKeys[k] + OtherGradient.channels[c].positionKeys[k], 1e-9, 1e-9));
				}
				for (std::size_t k = 0; k < Base.channels[c].rotationKeys.size(); ++k)
				{
					TASK_CHECK(NearVector(SummedGradient.channels[c].rotationKeys[k],
						Base.channels[c].rotationKeys[k] + OtherGradient.channels[c].rotationKeys[k], 1e-9, 1e-9));
				}
			}
		}

		return 0;
	}

	int Lifetime()
	{
		RefModel Reference = MakeReference();
		const double RawTimes[] = { 0.0, 0.31, 0.83, 1.27, 2.9 };
		const std::vector<double> Seconds(RawTimes, RawTimes + sizeof(RawTimes) / sizeof(RawTimes[0]));
		const std::vector<glm::dvec3> PerVertex = MakeCotangents(static_cast<int>(Reference.Vertices.size()));
		const std::vector<glm::dvec3> Cotangents = RepeatPerSample(PerVertex, static_cast<int>(Seconds.size()));

		// Record from a model that is then released.
		SkinningTape Tape;
		{
			SkeletalModel Model;
			BuildSkeletalModel(Reference, Model);
			TASK_CHECK(RecordSkinning(Model, Seconds, Tape));
		}

		const std::vector<glm::dvec3> Recorded = Tape.positions;

		// Recording another tape must not disturb the first.
		{
			RefModel Other = Reference;
			Other.Channels[0].Keys.Position[1].second += glm::dvec3(0.5, 0.0, 0.0);
			SkeletalModel OtherModel;
			BuildSkeletalModel(Other, OtherModel);
			SkinningTape OtherTape;
			TASK_CHECK(RecordSkinning(OtherModel, Seconds, OtherTape));
			TASK_CHECK(OtherTape.positions.size() == Tape.positions.size());
			for (std::size_t i = 0; i < Recorded.size(); ++i)
			{
				TASK_CHECK(glm::length(Tape.positions[i] - Recorded[i]) == 0.0);
			}
		}

		// Repeated back-propagation with different cotangents is independent.
		const std::vector<glm::dvec3> First = Cotangents;
		const std::vector<glm::dvec3> Second = RepeatPerSample(
			std::vector<glm::dvec3>(PerVertex.size(), glm::dvec3(0.7, -0.3, 0.2)),
			static_cast<int>(Seconds.size()));

		SkinningGradient FirstGradient;
		TASK_CHECK(BackpropSkinning(Tape, First, FirstGradient));
		SkinningGradient FirstAgain;
		TASK_CHECK(BackpropSkinning(Tape, First, FirstAgain));
		for (std::size_t c = 0; c < FirstGradient.channels.size(); ++c)
		{
			for (std::size_t k = 0; k < FirstGradient.channels[c].positionKeys.size(); ++k)
			{
				TASK_CHECK(NearVector(FirstAgain.channels[c].positionKeys[k], FirstGradient.channels[c].positionKeys[k], 1e-12, 1e-12));
			}
			for (std::size_t k = 0; k < FirstGradient.channels[c].rotationKeys.size(); ++k)
			{
				TASK_CHECK(NearVector(FirstAgain.channels[c].rotationKeys[k], FirstGradient.channels[c].rotationKeys[k], 1e-12, 1e-12));
			}
		}

		SkinningGradient SecondGradient;
		TASK_CHECK(BackpropSkinning(Tape, Second, SecondGradient));
		for (std::size_t c = 0; c < FirstGradient.channels.size(); ++c)
		{
			for (std::size_t k = 0; k < FirstGradient.channels[c].positionKeys.size(); ++k)
			{
				TASK_CHECK(!NearVector(SecondGradient.channels[c].positionKeys[k], FirstGradient.channels[c].positionKeys[k], 1e-12, 1e-12) ||
					glm::length(FirstGradient.channels[c].positionKeys[k]) < 1e-9);
			}
		}

		// Pre-populated output is overwritten (accumulates from zero each call).
		SkinningGradient Filled;
		Filled.channels.resize(1);
		Filled.channels[0].positionKeys.push_back(glm::dvec3(9.0, 9.0, 9.0));
		TASK_CHECK(BackpropSkinning(Tape, First, Filled));
		TASK_CHECK(NearVector(Filled.channels[0].positionKeys[0], FirstGradient.channels[0].positionKeys[0], 1e-12, 1e-12));

		// Malformed cotangents fail without changing the output.
		SkinningGradient Untouched;
		Untouched.channels.resize(1);
		Untouched.channels[0].positionKeys.push_back(glm::dvec3(1.0, 2.0, 3.0));
		const std::vector<glm::dvec3> Saved = Untouched.channels[0].positionKeys;
		std::vector<glm::dvec3> WrongLength = Cotangents;
		WrongLength.pop_back();
		TASK_CHECK(!BackpropSkinning(Tape, WrongLength, Untouched));
		std::vector<glm::dvec3> NotFinite = Cotangents;
		NotFinite[0].x = std::numeric_limits<double>::infinity();
		TASK_CHECK(!BackpropSkinning(Tape, NotFinite, Untouched));
		TASK_CHECK(Untouched.channels.size() == 1 && Untouched.channels[0].positionKeys.size() == 1);
		TASK_CHECK(Untouched.channels[0].positionKeys[0] == Saved[0]);

		// Visit counts come from the executed reverse loops and scale with the
		// model, not with the number of keys: at most samples * bones and
		// samples * weight entries.
		const std::size_t NumSamples = Seconds.size();
		const std::size_t NumBones = Reference.Bones.size();
		std::size_t NumInfluences = 0;
		for (std::size_t v = 0; v < Reference.Weights.size(); ++v)
		{
			NumInfluences += Reference.Weights[v].size();
		}
		TASK_CHECK(FirstGradient.reverseBoneVisits <= NumSamples * NumBones);
		TASK_CHECK(FirstGradient.reverseInfluenceVisits <= NumSamples * NumInfluences);
		TASK_CHECK(FirstGradient.reverseBoneVisits == NumSamples * NumBones);
		TASK_CHECK(FirstGradient.reverseInfluenceVisits == NumSamples * NumInfluences);

		// A model with more keys but the same bones/weights must not increase the
		// reverse visit counts.
		{
			RefModel Longer = Reference;
			Longer.Channels[0].Keys.Position.insert(Longer.Channels[0].Keys.Position.begin() + 1,
				std::make_pair(0.35, glm::dvec3(0.0, 0.1, 0.0)));
			Longer.Channels[0].Keys.Rotation.insert(Longer.Channels[0].Keys.Rotation.begin() + 1,
				std::make_pair(0.35, Normalized(0.6, 0.2, 0.3, 0.1)));
			SkeletalModel LongerModel;
			BuildSkeletalModel(Longer, LongerModel);
			SkinningTape LongerTape;
			TASK_CHECK(RecordSkinning(LongerModel, Seconds, LongerTape));
			SkinningGradient LongerGradient;
			TASK_CHECK(BackpropSkinning(LongerTape, Cotangents, LongerGradient));
			TASK_CHECK(LongerGradient.reverseBoneVisits == FirstGradient.reverseBoneVisits);
			TASK_CHECK(LongerGradient.reverseInfluenceVisits == FirstGradient.reverseInfluenceVisits);
		}

		// Editing the source animation after recording does not alter the tape.
		{
			SkeletalModel Model;
			BuildSkeletalModel(Reference, Model);
			SkinningTape LocalTape;
			TASK_CHECK(RecordSkinning(Model, Seconds, LocalTape));
			Model.GetAnimation().NodeAnimations[0].PositionKeys[0].Value += glm::vec3(5.0f, 0.0f, 0.0f);
			Model.GetAnimation().NodeAnimations[0].RotationKeys[0].Value = glm::quat(0.0f, 1.0f, 0.0f, 0.0f);
			for (std::size_t i = 0; i < LocalTape.positions.size(); ++i)
			{
				TASK_CHECK(glm::length(LocalTape.positions[i] - Recorded[i]) == 0.0);
			}
			SkinningGradient LocalGradient;
			TASK_CHECK(BackpropSkinning(LocalTape, First, LocalGradient));
			for (std::size_t c = 0; c < FirstGradient.channels.size(); ++c)
			{
				for (std::size_t k = 0; k < FirstGradient.channels[c].positionKeys.size(); ++k)
				{
					TASK_CHECK(NearVector(LocalGradient.channels[c].positionKeys[k], FirstGradient.channels[c].positionKeys[k], 1e-12, 1e-12));
				}
			}
		}

		return 0;
	}
}

// Registration.
extern const struct task_case task_cases[] = {
	{ "forward",       "ForwardMatchesUpdate", ForwardMatchesUpdate },
	{ "key_gradients", "KeyGradients",         KeyGradients },
	{ "shared_chain",  "SharedChain",          SharedChain },
	{ "lifetime",      "Lifetime",             Lifetime },
};
extern const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
