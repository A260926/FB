#include "fixture.h"
#include "animation/CrossFadeController.h"
#include <cassert>
#include <cmath>
#include <iostream>
static bool near(float a,float b){return std::fabs(a-b)<1e-4f;}
int main(){
  Skeleton skeleton=makeSkeleton();Clip a=makeClip(),b=makeClip(2,3);
  assert(near(a.GetStartTime(),2)&&near(a.GetEndTime(),5));
  Pose p=skeleton.GetRestPose();assert(near(a.Sample(p,2.5f),2.5f));
  assert(near(p.GetLocalTransform(0).position.x,10.5f));
  assert(near(p.GetLocalTransform(0).position.y,.1f));
  Pose end=skeleton.GetRestPose();a.SetLooping(false);a.Sample(end,5);
  assert(near(end.GetLocalTransform(0).position.z,5));a.SetLooping(true);
  Pose wrap=skeleton.GetRestPose();a.Sample(wrap,5);
  assert(near(wrap.GetLocalTransform(0).position.x,10)&&near(wrap.GetLocalTransform(0).position.z,3));
  std::cout<<"BASELINE_CLIP_ENDPOINT_AND_WRAP assertions=6\n";
  Clip zero=makeClip();
  for(unsigned i=0;i<zero.Size();++i){auto& t=zero[zero.GetIdAtIndex(i)];auto& pos=t.GetPositionTrack();auto& rot=t.GetRotationTrack();for(unsigned j=0;j<pos.Size();++j)pos[j].mTime-=2;for(unsigned j=0;j<rot.Size();++j)rot[j].mTime-=2;}
  zero.RecalculateDuration();FastClip fast=OptimizeClip(zero);Pose fp=skeleton.GetRestPose();fast.Sample(fp,1.25f);zero.Sample(p,1.25f);
  assert(len(fp.GetLocalTransform(0).position-p.GetLocalTransform(0).position)<1e-4f);
  CrossFadeController ctrl(skeleton);ctrl.Play(&a);ctrl.Update(.5f);
  assert(near(ctrl.GetCurrentPose().GetLocalTransform(0).position.x,10.5f));
  ctrl.FadeTo(&b,1);ctrl.Update(.5f);
  assert(near(ctrl.GetCurrentPose().GetLocalTransform(0).position.x,16));
  std::vector<mat4> palette;ctrl.GetCurrentPose().GetMatrixPalette(palette);
  auto inverseBind=skeleton.GetInvBindPose();assert(palette.size()==3&&inverseBind.size()==3);
  vec3 world=transformPoint(palette[2]*inverseBind[2],vec3(1,1,0));
  vec3 direct=transformPoint(ctrl.GetCurrentPose().GetGlobalTransform(2),vec3());
  assert(len(world-direct)<1e-4f);
  std::cout<<"BASELINE_CROSSFADE_FASTTRACK_PALETTE assertions=5\n";
}
