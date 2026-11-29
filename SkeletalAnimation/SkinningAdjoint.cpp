#include "SkinningAdjoint.h"

// The forward path mirrors SkeletalModel::Update:
//   * each input time is looped with fmod(seconds * TicksPerSecond, Duration),
//   * the animation is sampled with NodeAnimation_FindIndex semantics (the
//     right-hand interval at an internal key, the periodic endpoint at 0),
//   * translation uses glm::mix and rotation uses GLM's shortest-arc slerp,
//     including its near-collinear linear branch and float-typed epsilon.
// The reverse path is the exact real-valued adjoint of those operations.  It
// never evaluates a finite difference, never perturbs the recorded parameters,
// and never constructs a vertex-to-parameter Jacobian.

#include <cmath>

namespace SA
{
	namespace
	{
		// GLM's slerp compares cosTheta against epsilon<float>(); the record
		// must take the same branch even though it is kept in double.
		const double kSlerpEpsilon = static_cast<double>(1.1920928955078125e-7f);

		// Weight sums and unit-quaternion checks tolerate float construction.
		const double kWeightTolerance = 1e-4;
		const double kQuaternionTolerance = 1e-4;

		bool Finite(double a_Value)
		{
			return std::isfinite(a_Value);
		}

		bool Finite(const glm::dvec3& a_Value)
		{
			return Finite(a_Value.x) && Finite(a_Value.y) && Finite(a_Value.z);
		}

		bool Finite(const glm::dmat4& a_Value)
		{
			for (int Column = 0; Column < 4; ++Column)
			{
				for (int Row = 0; Row < 4; ++Row)
				{
					if (!Finite(a_Value[Column][Row]))
					{
						return false;
					}
				}
			}
			return true;
		}

		bool Finite(const glm::vec3& a_Value)
		{
			return Finite(static_cast<double>(a_Value.x)) &&
			       Finite(static_cast<double>(a_Value.y)) &&
			       Finite(static_cast<double>(a_Value.z));
		}

		bool Finite(const glm::quat& a_Value)
		{
			return Finite(static_cast<double>(a_Value.w)) &&
			       Finite(static_cast<double>(a_Value.x)) &&
			       Finite(static_cast<double>(a_Value.y)) &&
			       Finite(static_cast<double>(a_Value.z));
		}

		glm::dmat4 ToDouble(const glm::mat4x4& a_Source)
		{
			glm::dmat4 Result(0.0);
			for (int Column = 0; Column < 4; ++Column)
			{
				for (int Row = 0; Row < 4; ++Row)
				{
					Result[Column][Row] = static_cast<double>(a_Source[Column][Row]);
				}
			}
			return Result;
		}

		glm::dvec3 ToDouble(const glm::vec3& a_Source)
		{
			return glm::dvec3(static_cast<double>(a_Source.x),
			                  static_cast<double>(a_Source.y),
			                  static_cast<double>(a_Source.z));
		}

		glm::dquat ToDouble(const glm::quat& a_Source)
		{
			return glm::dquat(static_cast<double>(a_Source.w),
			                  static_cast<double>(a_Source.x),
			                  static_cast<double>(a_Source.y),
			                  static_cast<double>(a_Source.z));
		}

		glm::dvec3 TransformPoint(const glm::dmat4& a_Transform, const glm::dvec3& a_Position)
		{
			const glm::dvec4 Result = a_Transform * glm::dvec4(a_Position, 1.0);
			return glm::dvec3(Result.x, Result.y, Result.z);
		}

		// Replicates GLM's shortest-arc slerp (gtc/quaternion.inl).
		glm::dquat SlerpShortestArc(const glm::dquat& a_X, const glm::dquat& a_Y, double a_Factor,
		                            bool& a_NearLinear, double& a_Sign, glm::dquat& a_Z)
		{
			a_Z = a_Y;

			double CosTheta = glm::dot(a_X, a_Y);
			a_Sign = 1.0;
			if (CosTheta < 0.0)
			{
				a_Z = -a_Y;
				CosTheta = -CosTheta;
				a_Sign = -1.0;
			}

			if (CosTheta > 1.0 - kSlerpEpsilon)
			{
				a_NearLinear = true;
				return glm::dquat(
					a_X.w + a_Factor * (a_Z.w - a_X.w),
					a_X.x + a_Factor * (a_Z.x - a_X.x),
					a_X.y + a_Factor * (a_Z.y - a_X.y),
					a_X.z + a_Factor * (a_Z.z - a_X.z));
			}

			a_NearLinear = false;
			const double Angle = std::acos(CosTheta);
			const double Denominator = std::sin(Angle);
			return (std::sin((1.0 - a_Factor) * Angle) * a_X + std::sin(a_Factor * Angle) * a_Z) / Denominator;
		}

		// First interval i with time < keys[i + 1].Time; -1 at the periodic end.
		template <typename _Ty>
		int FindKeyIndex(const std::vector<sNodeAnimationKey<_Ty> >& a_Keys, double a_Time)
		{
			for (std::size_t i = 0; i + 1 < a_Keys.size(); ++i)
			{
				if (a_Time < static_cast<double>(a_Keys[i + 1].Time))
				{
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		template <typename _Ty>
		double FindKeyFactor(const std::vector<sNodeAnimationKey<_Ty> >& a_Keys, int a_Index, double a_Time)
		{
			if (a_Index < 0)
			{
				return 0.0;
			}
			const double Start = static_cast<double>(a_Keys[a_Index].Time);
			const double End = static_cast<double>(a_Keys[a_Index + 1].Time);
			return (a_Time - Start) / (End - Start);
		}

		template <typename _Ty>
		bool ValidateKeys(const std::vector<sNodeAnimationKey<_Ty> >& a_Keys, double a_Duration)
		{
			if (a_Keys.empty())
			{
				return false;
			}
			if (a_Keys.size() == 1)
			{
				return static_cast<double>(a_Keys[0].Time) == 0.0 &&
				       Finite(static_cast<double>(a_Keys[0].Time)) &&
				       Finite(a_Keys[0].Value);
			}
			double Previous = -1.0;
			for (std::size_t i = 0; i < a_Keys.size(); ++i)
			{
				const double Time = static_cast<double>(a_Keys[i].Time);
				if (!Finite(Time) || !Finite(a_Keys[i].Value))
				{
					return false;
				}
				if (i == 0)
				{
					if (Time != 0.0)
					{
						return false;
					}
				}
				else if (!(Time > Previous))
				{
					return false;
				}
				Previous = Time;
			}
			// The final key sits on the duration so the loop closes.
			return Previous == a_Duration;
		}

		// Component gradient of the rotation matrix of a unit quaternion.
		// GLM stores matrices column-major: a_RotationBar[Column][Row] is
		// dLoss/dR[Column][Row].  Returns dLoss/d(w, x, y, z).
		glm::dvec4 QuaternionComponentGradient(const glm::dmat3& a_RotationBar, const glm::dquat& a_Quaternion)
		{
			const double W = a_Quaternion.w;
			const double X = a_Quaternion.x;
			const double Y = a_Quaternion.y;
			const double Z = a_Quaternion.z;

			// d(rotation matrix)[Column][Row] / d(w, x, y, z).
			double E[3][3][4];

			E[0][0][0] = 0.0;      E[0][0][1] = 0.0;      E[0][0][2] = -4.0 * Y; E[0][0][3] = -4.0 * Z;
			E[0][1][0] = 2.0 * Z;  E[0][1][1] = 2.0 * Y;  E[0][1][2] = 2.0 * X;  E[0][1][3] = 2.0 * W;
			E[0][2][0] = -2.0 * Y; E[0][2][1] = 2.0 * Z;  E[0][2][2] = -2.0 * W; E[0][2][3] = 2.0 * X;

			E[1][0][0] = -2.0 * Z; E[1][0][1] = 2.0 * Y;  E[1][0][2] = 2.0 * X;  E[1][0][3] = -2.0 * W;
			E[1][1][0] = 0.0;      E[1][1][1] = -4.0 * X; E[1][1][2] = 0.0;      E[1][1][3] = -4.0 * Z;
			E[1][2][0] = 2.0 * X;  E[1][2][1] = 2.0 * W;  E[1][2][2] = 2.0 * Z;  E[1][2][3] = 2.0 * Y;

			E[2][0][0] = 2.0 * Y;  E[2][0][1] = 2.0 * Z;  E[2][0][2] = 2.0 * W;  E[2][0][3] = 2.0 * X;
			E[2][1][0] = -2.0 * X; E[2][1][1] = -2.0 * W; E[2][1][2] = 2.0 * Z;  E[2][1][3] = 2.0 * Y;
			E[2][2][0] = 0.0;      E[2][2][1] = -4.0 * X; E[2][2][2] = -4.0 * Y; E[2][2][3] = 0.0;

			glm::dvec4 Gradient(0.0, 0.0, 0.0, 0.0);
			for (int Column = 0; Column < 3; ++Column)
			{
				for (int Row = 0; Row < 3; ++Row)
				{
					const double Bar = a_RotationBar[Column][Row];
					for (int Component = 0; Component < 4; ++Component)
					{
						Gradient[Component] += Bar * E[Column][Row][Component];
					}
				}
			}
			return Gradient;
		}

		// Chain rule from dLoss/dq(w, x, y, z) to dLoss/d(delta) for q * Exp(delta).
		glm::dvec3 RightPerturbationGradient(const glm::dquat& a_Quaternion, const glm::dvec4& a_ComponentGradient)
		{
			const double W = a_Quaternion.w;
			const glm::dvec3 Vector(a_Quaternion.x, a_Quaternion.y, a_Quaternion.z);
			const glm::dvec3 GradientVector(a_ComponentGradient.y, a_ComponentGradient.z, a_ComponentGradient.w);
			const double GradientW = a_ComponentGradient.x;

			return 0.5 * (W * GradientVector - GradientW * Vector - glm::cross(Vector, GradientVector));
		}

		// Full validation of the single-mesh character and its animation.
		bool ValidateModel(const SkeletalModel& a_Model)
		{
			if (a_Model.GetNumMeshes() != 1)
			{
				return false;
			}

			const sAnimatedMesh& Mesh = a_Model.GetMesh(0);
			const std::size_t NumVertices = Mesh.NumVertices;
			if (NumVertices == 0 || Mesh.pVertices == NULL)
			{
				return false;
			}
			for (std::size_t v = 0; v < NumVertices; ++v)
			{
				if (!Finite(Mesh.pVertices[v]))
				{
					return false;
				}
			}

			const sSkeleton& Skeleton = a_Model.GetSkeleton();
			const std::size_t NumBones = Skeleton.Bones.size();
			if (NumBones == 0)
			{
				return false;
			}

			if (!Finite(ToDouble(a_Model.GetGlobalInverseTransform())))
			{
				return false;
			}

			for (std::size_t i = 0; i < NumBones; ++i)
			{
				const sBone& Bone = Skeleton.Bones[i];
				if (Bone.Name.empty())
				{
					return false;
				}
				for (std::size_t j = i + 1; j < NumBones; ++j)
				{
					if (Skeleton.Bones[j].Name == Bone.Name)
					{
						return false;
					}
				}
				if (Bone.NumChildren > 0 && Bone.pChildren == NULL)
				{
					return false;
				}
				if (Bone.NumWeights > 0 && Bone.pWeights == NULL)
				{
					return false;
				}
				if (!Finite(ToDouble(Bone.NodeTransform)) || !Finite(ToDouble(Bone.OffsetMatrix)))
				{
					return false;
				}
			}

			// Weights: finite, non-negative, valid vertices, unit per-vertex sums.
			std::vector<double> WeightSums(NumVertices, 0.0);
			for (std::size_t i = 0; i < NumBones; ++i)
			{
				const sBone& Bone = Skeleton.Bones[i];
				for (unsigned int w = 0; w < Bone.NumWeights; ++w)
				{
					const sWeight& Weight = Bone.pWeights[w];
					if (Weight.VertexID >= NumVertices)
					{
						return false;
					}
					const double Value = static_cast<double>(Weight.Weight);
					if (!Finite(Value) || Value < 0.0)
					{
						return false;
					}
					WeightSums[Weight.VertexID] += Value;
				}
			}
			for (std::size_t v = 0; v < NumVertices; ++v)
			{
				if (std::fabs(WeightSums[v] - 1.0) > kWeightTolerance)
				{
					return false;
				}
			}

			// Hierarchy: exactly one root, one parent per other bone, no cycles
			// (which also makes every bone reachable).  The root is identified
			// structurally, not by its position in the bone array.
			std::vector<int> Parent(NumBones, -2);
			for (std::size_t i = 0; i < NumBones; ++i)
			{
				const sBone& Bone = Skeleton.Bones[i];
				for (unsigned int c = 0; c < Bone.NumChildren; ++c)
				{
					const unsigned int Child = Bone.pChildren[c];
					if (Child >= NumBones || Child == i)
					{
						return false;
					}
					if (Parent[Child] != -2)
					{
						return false;
					}
					Parent[Child] = static_cast<int>(i);
				}
			}
			std::size_t RootCount = 0;
			for (std::size_t i = 0; i < NumBones; ++i)
			{
				if (Parent[i] == -2)
				{
					++RootCount;
				}
			}
			if (RootCount != 1)
			{
				return false;
			}
			for (std::size_t i = 0; i < NumBones; ++i)
			{
				int Current = static_cast<int>(i);
				std::size_t Steps = 0;
				while (Parent[Current] != -2)
				{
					Current = Parent[Current];
					if (++Steps > NumBones)
					{
						return false;
					}
				}
			}

			// Animation: positive timing, unique matching channel names, valid keys.
			const sAnimation& Animation = a_Model.GetAnimation();
			const double Duration = static_cast<double>(Animation.Duration);
			const double TicksPerSecond = static_cast<double>(Animation.TicksPerSecond);
			if (!Finite(TicksPerSecond) || !(TicksPerSecond > 0.0))
			{
				return false;
			}
			if (!Finite(Duration) || !(Duration > 0.0))
			{
				return false;
			}

			std::vector<int> ChannelOfBone(NumBones, -1);
			for (std::size_t i = 0; i < Animation.NodeAnimations.size(); ++i)
			{
				const sNodeAnimation& Channel = Animation.NodeAnimations[i];
				const unsigned int BoneIndex = Skeleton_FindBoneIndex(Skeleton, Channel.Name);
				if (BoneIndex == static_cast<unsigned int>(-1))
				{
					return false;
				}
				if (ChannelOfBone[BoneIndex] != -1)
				{
					return false;
				}
				ChannelOfBone[BoneIndex] = static_cast<int>(i);
				for (std::size_t j = i + 1; j < Animation.NodeAnimations.size(); ++j)
				{
					if (Animation.NodeAnimations[j].Name == Channel.Name)
					{
						return false;
					}
				}
				if (!ValidateKeys(Channel.PositionKeys, Duration) ||
				    !ValidateKeys(Channel.RotationKeys, Duration))
				{
					return false;
				}
				for (std::size_t k = 0; k < Channel.RotationKeys.size(); ++k)
				{
					const glm::dquat Q = ToDouble(Channel.RotationKeys[k].Value);
					if (std::fabs(glm::length(Q) - 1.0) > kQuaternionTolerance)
					{
						return false;
					}
				}
			}

			return true;
		}
	}

	bool RecordSkinning(const SkeletalModel& a_Model, const std::vector<double>& a_Seconds, SkinningTape& a_Tape)
	{
		// Range-check the sample times first; the record stays untouched on failure.
		if (a_Seconds.empty() || a_Seconds.size() > 64)
		{
			return false;
		}
		for (std::size_t i = 0; i < a_Seconds.size(); ++i)
		{
			if (!Finite(a_Seconds[i]) || a_Seconds[i] < 0.0 || a_Seconds[i] > 30.0)
			{
				return false;
			}
		}

		if (!ValidateModel(a_Model))
		{
			return false;
		}

		const sSkeleton& Skeleton = a_Model.GetSkeleton();
		const sAnimation& Animation = a_Model.GetAnimation();
		const sAnimatedMesh& Mesh = a_Model.GetMesh(0);

		const std::size_t NumBones = Skeleton.Bones.size();
		const std::size_t NumVertices = Mesh.NumVertices;
		const std::size_t NumSamples = a_Seconds.size();
		const std::size_t NumChannels = Animation.NodeAnimations.size();

		detail::SkinningTapeData Data;
		Data.numSamples = NumSamples;
		Data.numVertices = NumVertices;
		Data.numBones = NumBones;
		Data.numChannels = NumChannels;

		Data.globalInverse = ToDouble(a_Model.GetGlobalInverseTransform());

		Data.vertices.resize(NumVertices);
		for (std::size_t v = 0; v < NumVertices; ++v)
		{
			Data.vertices[v] = ToDouble(Mesh.pVertices[v]);
		}

		// Parent array from the child lists; validated above.
		Data.parent.assign(NumBones, -1);
		for (std::size_t i = 0; i < NumBones; ++i)
		{
			const sBone& Bone = Skeleton.Bones[i];
			for (unsigned int c = 0; c < Bone.NumChildren; ++c)
			{
				Data.parent[Bone.pChildren[c]] = static_cast<int>(i);
			}
		}

		// Parent-before-child topological order (the array itself need not be).
		{
			std::vector<int> RemainingParents(NumBones, 0);
			for (std::size_t i = 0; i < NumBones; ++i)
			{
				for (unsigned int c = 0; c < Skeleton.Bones[i].NumChildren; ++c)
				{
					++RemainingParents[Skeleton.Bones[i].pChildren[c]];
				}
			}
			Data.topo.clear();
			Data.topo.reserve(NumBones);
			for (std::size_t i = 0; i < NumBones; ++i)
			{
				if (RemainingParents[i] == 0)
				{
					Data.topo.push_back(static_cast<int>(i));
				}
			}
			for (std::size_t h = 0; h < Data.topo.size(); ++h)
			{
				const int Bone = Data.topo[h];
				const sBone& BoneData = Skeleton.Bones[Bone];
				for (unsigned int c = 0; c < BoneData.NumChildren; ++c)
				{
					const int Child = static_cast<int>(BoneData.pChildren[c]);
					if (--RemainingParents[Child] == 0)
					{
						Data.topo.push_back(Child);
					}
				}
			}
		}

		Data.offsets.resize(NumBones);
		Data.channelOfBone.assign(NumBones, -1);
		Data.positionKeyCount.assign(NumChannels, 0);
		Data.rotationKeyCount.assign(NumChannels, 0);
		Data.weights.resize(NumBones);

		for (std::size_t i = 0; i < NumBones; ++i)
		{
			Data.offsets[i] = ToDouble(Skeleton.Bones[i].OffsetMatrix);
			Data.weights[i].reserve(Skeleton.Bones[i].NumWeights);
			for (unsigned int w = 0; w < Skeleton.Bones[i].NumWeights; ++w)
			{
				Data.weights[i].push_back(std::make_pair(static_cast<int>(Skeleton.Bones[i].pWeights[w].VertexID),
				                                         static_cast<double>(Skeleton.Bones[i].pWeights[w].Weight)));
			}
		}

		for (std::size_t c = 0; c < NumChannels; ++c)
		{
			const sNodeAnimation& Channel = Animation.NodeAnimations[c];
			const unsigned int BoneIndex = Skeleton_FindBoneIndex(Skeleton, Channel.Name);
			Data.channelOfBone[BoneIndex] = static_cast<int>(c);
			Data.positionKeyCount[c] = Channel.PositionKeys.size();
			Data.rotationKeyCount[c] = Channel.RotationKeys.size();
		}

		const double Duration = static_cast<double>(Animation.Duration);
		const double TicksPerSecond = static_cast<double>(Animation.TicksPerSecond);

		Data.samples.resize(NumSamples * NumBones);

		std::vector<glm::dvec3> Positions(NumSamples * NumVertices);
		std::vector<double> SampleTimes(NumSamples);

		for (std::size_t s = 0; s < NumSamples; ++s)
		{
			const double LoopTime = std::fmod(a_Seconds[s] * TicksPerSecond, Duration);
			SampleTimes[s] = LoopTime;

			for (std::size_t h = 0; h < Data.topo.size(); ++h)
			{
				const int Bone = Data.topo[h];
				const sBone& BoneData = Skeleton.Bones[Bone];
				detail::SkinningBoneSample& Sample = Data.samples[s * NumBones + Bone];

				const int ChannelIndex = Data.channelOfBone[Bone];
				Sample.animated = (ChannelIndex >= 0);

				if (Sample.animated)
				{
					const sNodeAnimation& Channel = Animation.NodeAnimations[ChannelIndex];

					glm::dvec3 Translation(0.0, 0.0, 0.0);
					if (Channel.PositionKeys.size() == 1)
					{
						Sample.positionSingle = true;
						Sample.positionKey0 = 0;
						Sample.positionKey1 = 0;
						Sample.positionFactor = 0.0;
						Translation = ToDouble(Channel.PositionKeys[0].Value);
					}
					else
					{
						const int Raw = FindKeyIndex(Channel.PositionKeys, LoopTime);
						const int Index = (Raw < 0) ? 0 : Raw;
						Sample.positionSingle = false;
						Sample.positionKey0 = Index;
						Sample.positionKey1 = Index + 1;
						// The periodic endpoint returns to key 0 (factor 0).
						Sample.positionFactor = (Raw < 0) ? 0.0 : FindKeyFactor(Channel.PositionKeys, Index, LoopTime);
						const glm::dvec3 Start = ToDouble(Channel.PositionKeys[Index].Value);
						const glm::dvec3 End = ToDouble(Channel.PositionKeys[Index + 1].Value);
						Translation = Start + Sample.positionFactor * (End - Start);
					}

					glm::dquat Rotation(1.0, 0.0, 0.0, 0.0);
					if (Channel.RotationKeys.size() == 1)
					{
						Sample.rotationSingle = true;
						Sample.rotationKey0 = 0;
						Sample.rotationKey1 = 0;
						Sample.rotationFactor = 0.0;
						Sample.rotationX = ToDouble(Channel.RotationKeys[0].Value);
						Sample.rotationY = Sample.rotationX;
						Sample.rotationZ = Sample.rotationX;
						Sample.rotationS = Sample.rotationX;
						Rotation = Sample.rotationS;
					}
					else
					{
						const int Raw = FindKeyIndex(Channel.RotationKeys, LoopTime);
						const int Index = (Raw < 0) ? 0 : Raw;
						Sample.rotationSingle = false;
						Sample.rotationKey0 = Index;
						Sample.rotationKey1 = Index + 1;
						// The periodic endpoint returns to key 0 (factor 0).
						Sample.rotationFactor = (Raw < 0) ? 0.0 : FindKeyFactor(Channel.RotationKeys, Index, LoopTime);
						Sample.rotationX = ToDouble(Channel.RotationKeys[Index].Value);
						Sample.rotationY = ToDouble(Channel.RotationKeys[Index + 1].Value);

						const glm::dquat Interpolated = SlerpShortestArc(
							Sample.rotationX, Sample.rotationY, Sample.rotationFactor,
							Sample.nearLinear, Sample.rotationSign, Sample.rotationZ);
						Sample.rotationS = Interpolated;

						if (!Sample.nearLinear)
						{
							const double CosTheta = glm::dot(Sample.rotationX, Sample.rotationZ);
							const double Angle = std::acos(CosTheta);
							Sample.cosTheta = CosTheta;
							Sample.theta = Angle;
							Sample.sinTheta = std::sin(Angle);
							Sample.coefA = std::sin((1.0 - Sample.rotationFactor) * Angle);
							Sample.coefB = std::sin(Sample.rotationFactor * Angle);
						}
						Rotation = Sample.rotationS;
					}

					Sample.local = glm::translate(Translation) * glm::toMat4(Rotation);
				}
				else
				{
					Sample.local = ToDouble(BoneData.NodeTransform);
				}

				const int ParentIndex = Data.parent[Bone];
				Sample.global = (ParentIndex < 0)
					? Sample.local
					: Data.samples[s * NumBones + ParentIndex].global * Sample.local;

				Sample.final = Data.globalInverse * Sample.global * Data.offsets[Bone];
			}

			// Skinned positions for this sample.
			glm::dvec3* SamplePositions = &Positions[s * NumVertices];
			for (std::size_t b = 0; b < NumBones; ++b)
			{
				const detail::SkinningBoneSample& Sample = Data.samples[s * NumBones + b];
				const std::vector<std::pair<int, double> >& Weights = Data.weights[b];
				for (std::size_t w = 0; w < Weights.size(); ++w)
				{
					const int Vertex = Weights[w].first;
					SamplePositions[Vertex] += Weights[w].second * TransformPoint(Sample.final, Data.vertices[Vertex]);
				}
			}
		}

		SkinningTape Result;
		Result.positions = Positions;
		Result.m_Data = Data;

		a_Tape = Result;
		return true;
	}

	bool BackpropSkinning(const SkinningTape& a_Tape, const std::vector<glm::dvec3>& a_Cotangents, SkinningGradient& a_Gradient)
	{
		const detail::SkinningTapeData& Data = a_Tape.m_Data;

		const std::size_t NumSamples = Data.numSamples;
		const std::size_t NumBones = Data.numBones;
		const std::size_t NumVertices = Data.numVertices;
		const std::size_t NumChannels = Data.numChannels;

		if (NumSamples == 0 || NumBones == 0 || NumVertices == 0)
		{
			return false;
		}
		if (a_Tape.positions.size() != NumSamples * NumVertices)
		{
			return false;
		}
		if (a_Cotangents.size() != NumSamples * NumVertices)
		{
			return false;
		}
		for (std::size_t i = 0; i < a_Cotangents.size(); ++i)
		{
			if (!Finite(a_Cotangents[i]))
			{
				return false;
			}
		}
		if (Data.topo.size() != NumBones)
		{
			return false;
		}

		SkinningGradient Result;
		Result.channels.resize(NumChannels);
		for (std::size_t c = 0; c < NumChannels; ++c)
		{
			Result.channels[c].positionKeys.assign(Data.positionKeyCount[c], glm::dvec3(0.0, 0.0, 0.0));
			Result.channels[c].rotationKeys.assign(Data.rotationKeyCount[c], glm::dvec3(0.0, 0.0, 0.0));
		}

		const glm::dmat4 GlobalInverseTranspose = glm::transpose(Data.globalInverse);

		std::vector<glm::dmat4> BarFinal(NumBones);
		std::vector<glm::dmat4> BarGlobal(NumBones);
		std::vector<glm::dmat4> BarLocal(NumBones);

		for (std::size_t s = 0; s < NumSamples; ++s)
		{
			const detail::SkinningBoneSample* Samples = &Data.samples[s * NumBones];
			const glm::dvec3* Cotangents = &a_Cotangents[s * NumVertices];

			for (std::size_t b = 0; b < NumBones; ++b)
			{
				BarFinal[b] = glm::dmat4(0.0);
				BarGlobal[b] = glm::dmat4(0.0);
			}

			// Vertex cotangents merge into the bones that influence them.
			for (std::size_t b = 0; b < NumBones; ++b)
			{
				const std::vector<std::pair<int, double> >& Weights = Data.weights[b];
				glm::dmat4& Bar = BarFinal[b];
				for (std::size_t w = 0; w < Weights.size(); ++w)
				{
					const int Vertex = Weights[w].first;
					const double Weight = Weights[w].second;
					const glm::dvec3& Cotangent = Cotangents[Vertex];
					const glm::dvec3& Position = Data.vertices[Vertex];
					const glm::dvec4 Homogeneous(Position, 1.0);

					for (int Column = 0; Column < 4; ++Column)
					{
						const double X = Weight * Homogeneous[Column];
						Bar[Column][0] += X * Cotangent.x;
						Bar[Column][1] += X * Cotangent.y;
						Bar[Column][2] += X * Cotangent.z;
					}
					++Result.reverseInfluenceVisits;
				}
			}

			// A single reverse sweep along the parent chain.
			for (std::size_t h = NumBones; h-- > 0; )
			{
				const int Bone = Data.topo[h];
				const detail::SkinningBoneSample& Sample = Samples[Bone];
				const int ParentIndex = Data.parent[Bone];

				BarGlobal[Bone] += GlobalInverseTranspose * BarFinal[Bone] * glm::transpose(Data.offsets[Bone]);
				++Result.reverseBoneVisits;

				if (ParentIndex < 0)
				{
					BarLocal[Bone] = BarGlobal[Bone];
				}
				else
				{
					BarLocal[Bone] = glm::transpose(Samples[ParentIndex].global) * BarGlobal[Bone];
					BarGlobal[ParentIndex] += BarGlobal[Bone] * glm::transpose(Sample.local);
				}

				if (!Sample.animated)
				{
					continue;
				}

				const int ChannelIndex = Data.channelOfBone[Bone];
				if (ChannelIndex < 0)
				{
					continue;
				}

				SkinningKeyGradient& ChannelGradient = Result.channels[ChannelIndex];

				// Translation keys: dLoss/dT is column 3 of the local gradient.
				const glm::dvec3 TranslationGradient(BarLocal[Bone][3][0],
				                                     BarLocal[Bone][3][1],
				                                     BarLocal[Bone][3][2]);
				if (Sample.positionSingle)
				{
					ChannelGradient.positionKeys[0] += TranslationGradient;
				}
				else
				{
					ChannelGradient.positionKeys[Sample.positionKey0] += (1.0 - Sample.positionFactor) * TranslationGradient;
					ChannelGradient.positionKeys[Sample.positionKey1] += Sample.positionFactor * TranslationGradient;
				}

				// Rotation keys.
				glm::dmat3 RotationBar;
				for (int Column = 0; Column < 3; ++Column)
				{
					for (int Row = 0; Row < 3; ++Row)
					{
						RotationBar[Column][Row] = BarLocal[Bone][Column][Row];
					}
				}
				const glm::dvec4 QuaternionBar = QuaternionComponentGradient(RotationBar, Sample.rotationS);

				if (Sample.rotationSingle)
				{
					ChannelGradient.rotationKeys[0] += RightPerturbationGradient(Sample.rotationS, QuaternionBar);
				}
				else if (Sample.nearLinear)
				{
					// S = X + t * (Z - X), so the endpoint bars are (1 - t) and t.
					const glm::dvec4 BarX = (1.0 - Sample.rotationFactor) * QuaternionBar;
					const glm::dvec4 BarZ = Sample.rotationFactor * QuaternionBar;
					ChannelGradient.rotationKeys[Sample.rotationKey0] += RightPerturbationGradient(Sample.rotationX, BarX);
					ChannelGradient.rotationKeys[Sample.rotationKey1] += RightPerturbationGradient(Sample.rotationY, Sample.rotationSign * BarZ);
				}
				else
				{
					const double SinTheta = Sample.sinTheta;
					const double CosTheta = Sample.cosTheta;

					const glm::dvec4 XComponents(Sample.rotationX.w, Sample.rotationX.x, Sample.rotationX.y, Sample.rotationX.z);
					const glm::dvec4 ZComponents(Sample.rotationZ.w, Sample.rotationZ.x, Sample.rotationZ.y, Sample.rotationZ.z);
					const glm::dvec4 SComponents(Sample.rotationS.w, Sample.rotationS.x, Sample.rotationS.y, Sample.rotationS.z);

					const double XWeighted = glm::dot(XComponents, QuaternionBar);
					const double ZWeighted = glm::dot(ZComponents, QuaternionBar);
					const double SWeighted = glm::dot(SComponents, QuaternionBar);

					const double Alpha = (1.0 - Sample.rotationFactor) * std::cos((1.0 - Sample.rotationFactor) * Sample.theta);
					const double Beta = Sample.rotationFactor * std::cos(Sample.rotationFactor * Sample.theta);
					const double Bracket = Alpha * XWeighted + Beta * ZWeighted - CosTheta * SWeighted;
					const double Correction = Bracket / (SinTheta * SinTheta);

					const glm::dvec4 BarX = (Sample.coefA / SinTheta) * QuaternionBar - Correction * ZComponents;
					const glm::dvec4 BarZ = (Sample.coefB / SinTheta) * QuaternionBar - Correction * XComponents;

					ChannelGradient.rotationKeys[Sample.rotationKey0] += RightPerturbationGradient(Sample.rotationX, BarX);
					ChannelGradient.rotationKeys[Sample.rotationKey1] += RightPerturbationGradient(Sample.rotationY, Sample.rotationSign * BarZ);
				}
			}
		}

		a_Gradient = Result;
		return true;
	}
}
