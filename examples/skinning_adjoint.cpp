// One step of translation-key descent on a real forward + adjoint pass.
//
// A single-mesh character is posed with a two-key translation channel on its
// root bone.  We declare a target position for one surface vertex, run the
// real RecordSkinning / BackpropSkinning pair to get the squared-error gradient
// with respect to the translation keys, take a gradient step, and assert that
// the surface error actually went down.

#include "SkeletalAnimation/SkinningAdjoint.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace SA;

namespace
{
	void BuildCharacter(SkeletalModel& a_Model)
	{
		sSkeleton& Skeleton = a_Model.GetSkeleton();
		Skeleton.Bones.resize(2);

		sBone& Root = Skeleton.Bones[0];
		Root.Name = "root";
		Root.NodeTransform = glm::mat4(1);
		Root.OffsetMatrix = glm::mat4(1);
		Root.FinalTransformation = glm::mat4(1);
		Root.NumChildren = 1;
		Root.pChildren = new unsigned int[1];
		Root.pChildren[0] = 1;
		Root.NumWeights = 0;
		Root.pWeights = NULL;

		sBone& Child = Skeleton.Bones[1];
		Child.Name = "child";
		Child.NodeTransform = glm::translate(glm::vec3(0.0f, 1.0f, 0.0f));
		Child.OffsetMatrix = glm::translate(glm::vec3(0.0f, -1.0f, 0.0f));
		Child.FinalTransformation = glm::mat4(1);
		Child.NumChildren = 0;
		Child.pChildren = NULL;
		Child.NumWeights = 1;
		Child.pWeights = new sWeight[1];
		Child.pWeights[0].VertexID = 0;
		Child.pWeights[0].Weight = 1.0f;

		sAnimatedMesh Mesh = {};
		Mesh.NumVertices = 1;
		Mesh.pVertices = new glm::vec3[1];
		Mesh.pVertices[0] = glm::vec3(1.0f, 0.0f, 0.0f);
		Mesh.pNormals = new glm::vec3[1];
		Mesh.pNormals[0] = glm::vec3(0.0f, 1.0f, 0.0f);
		Mesh.pTransformedVertices = new glm::vec3[1];
		Mesh.pTransformedNormals = new glm::vec3[1];
		a_Model.AddMesh(Mesh);

		sAnimation& Animation = a_Model.GetAnimation();
		Animation.Duration = 2.0f;
		Animation.TicksPerSecond = 1.0f;

		sNodeAnimation Channel;
		Channel.Name = "root";
		Channel.PositionKeys.resize(2);
		Channel.PositionKeys[0].Time = 0.0f;
		Channel.PositionKeys[0].Value = glm::vec3(0.0f, 0.0f, 0.0f);
		Channel.PositionKeys[1].Time = 2.0f;
		Channel.PositionKeys[1].Value = glm::vec3(1.0f, 0.0f, 0.0f);
		Channel.RotationKeys.resize(2);
		Channel.RotationKeys[0].Time = 0.0f;
		Channel.RotationKeys[0].Value = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		Channel.RotationKeys[1].Time = 2.0f;
		Channel.RotationKeys[1].Value = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		Animation.NodeAnimations.push_back(Channel);
	}

	double SquaredError(const glm::dvec3& a_Position, const glm::dvec3& a_Target)
	{
		const glm::dvec3 Difference = a_Position - a_Target;
		return glm::dot(Difference, Difference);
	}
}

int main()
{
	SkeletalModel Model;
	BuildCharacter(Model);

	// The surface point we want to move to a target, and one sample time.
	const glm::dvec3 Target(3.0, 1.0, -1.0);
	const std::vector<double> Seconds = { 0.5 };

	SkinningTape Tape;
	if (!RecordSkinning(Model, Seconds, Tape))
	{
		return 10;
	}
	if (Tape.positions.size() != 1)
	{
		return 11;
	}

	const double ErrorBefore = SquaredError(Tape.positions[0], Target);

	// d(||position - target||^2) / d(position) = 2 * (position - target).
	const std::vector<glm::dvec3> Cotangents = { 2.0 * (Tape.positions[0] - Target) };

	SkinningGradient Gradient;
	if (!BackpropSkinning(Tape, Cotangents, Gradient))
	{
		return 12;
	}
	if (Gradient.channels.size() != 1 ||
	    Gradient.channels[0].positionKeys.size() != 2)
	{
		return 13;
	}

	// Step the two translation keys downhill on the surface error.
	const double Step = 0.25;
	sNodeAnimation& Channel = Model.GetAnimation().NodeAnimations[0];
	Channel.PositionKeys[0].Value -= glm::vec3(Step * Gradient.channels[0].positionKeys[0]);
	Channel.PositionKeys[1].Value -= glm::vec3(Step * Gradient.channels[0].positionKeys[1]);

	SkinningTape SteppedTape;
	if (!RecordSkinning(Model, Seconds, SteppedTape))
	{
		return 14;
	}
	const double ErrorAfter = SquaredError(SteppedTape.positions[0], Target);

	if (!(ErrorAfter < ErrorBefore))
	{
		return 15;
	}

	std::printf("SKINNING_ADJOINT_DEMO error_before=%.6f error_after=%.6f\n", ErrorBefore, ErrorAfter);
	std::printf("SKINNING_ADJOINT_DEMO_OK\n");
	return 0;
}
