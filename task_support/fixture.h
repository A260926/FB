// Tiny legal production fixture, no adjoint implementation.
#pragma once
#include "SkeletalAnimation/SkeletalModel.h"
namespace skin_fixture {
inline void make(SA::SkeletalModel& m) {
 using namespace SA;
 auto &s=m.GetSkeleton();s.Bones.resize(1);auto &b=s.Bones[0];
 b.Name="root";b.NodeTransform=glm::mat4(1);b.OffsetMatrix=glm::mat4(1);b.FinalTransformation=glm::mat4(1);
 b.NumChildren=0;b.pChildren=nullptr;b.NumWeights=1;b.pWeights=new sWeight[1]{{0,1}};
 sAnimatedMesh mesh={};mesh.NumVertices=1;mesh.pVertices=new glm::vec3[1]{glm::vec3(2,1,0)};
 mesh.pNormals=new glm::vec3[1]{glm::vec3(0,1,0)};mesh.pTransformedVertices=new glm::vec3[1];mesh.pTransformedNormals=new glm::vec3[1];m.AddMesh(mesh);
 auto &a=m.GetAnimation();a.Duration=2;a.TicksPerSecond=1;sNodeAnimation c;c.Name="root";
 c.PositionKeys.push_back({glm::vec3(1,0,0),0});c.PositionKeys.push_back({glm::vec3(3,0,0),2});
 c.RotationKeys.push_back({glm::quat(1,0,0,0),0});c.RotationKeys.push_back({glm::quat(1,0,0,0),2});a.NodeAnimations.push_back(c);
}
}
