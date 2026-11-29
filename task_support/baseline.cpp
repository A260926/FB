#include "SkeletalAnimation/SkeletalModel.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main(){
 SA::SkeletalModel m;
 SA::sBone b{}; b.Name="root";b.NodeTransform=b.OffsetMatrix=glm::mat4(1);b.NumWeights=1;b.pWeights=new SA::sWeight[1]{{0,1}};b.NumChildren=0;b.pChildren=nullptr;
 m.GetSkeleton().Bones.push_back(b);
 SA::sAnimatedMesh mesh{};mesh.NumVertices=1;mesh.pVertices=new glm::vec3[1]{glm::vec3(1,0,0)};mesh.pNormals=new glm::vec3[1]{glm::vec3(0,0,1)};mesh.pTransformedVertices=new glm::vec3[1];mesh.pTransformedNormals=new glm::vec3[1];mesh.NumIndices=0;mesh.pIndices=nullptr;m.AddMesh(mesh);
 auto &a=m.GetAnimation();a.Duration=2;a.TicksPerSecond=1;
 SA::sNodeAnimation track;track.Name="root";
 track.PositionKeys.push_back({glm::vec3(0),0});
 track.RotationKeys.push_back({glm::quat(1,0,0,0),0});
 track.RotationKeys.push_back({glm::angleAxis(glm::radians(120.f),glm::vec3(0,0,1)),2});
 a.NodeAnimations.push_back(track);m.Update(.5f);
 auto v=m.GetMesh(0).pTransformedVertices[0];
 assert(std::fabs(v.x-std::sqrt(3.f)/2)<2e-6 && std::fabs(v.y-.5f)<2e-6);
 auto n=m.GetMesh(0).pTransformedNormals[0];assert(std::fabs(n.z-1)<1e-6);
 std::cout<<"SKELETAL_BASELINE t=0.5 x="<<v.x<<" y="<<v.y<<" normal_z="<<n.z<<"\n";
}
