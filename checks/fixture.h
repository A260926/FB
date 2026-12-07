#pragma once
#include "animation/Clip.h"
#include "animation/Skeleton.h"
inline Skeleton makeSkeleton() {
  Pose p(3); p.SetParent(0,-1);p.SetParent(1,0);p.SetParent(2,1);
  p.SetLocalTransform(1,Transform(vec3(0,1,0),quat(),vec3(1,1,1)));
  p.SetLocalTransform(2,Transform(vec3(1,0,0),quat(),vec3(1,1,1)));
  return Skeleton(p,p,{"root","hip","hand"});
}
inline Clip makeClip(float distanceScale=1, float arm=1) {
  Clip clip;clip.SetName("turn-with-pause");
  auto& t=clip[0];auto& p=t.GetPositionTrack();auto& q=t.GetRotationTrack();
  p.Resize(4);q.Resize(4);
  const float xs[]={10,11,11,11}, zs[]={3,3,3,5}, ys[]={0,.2f,0,0};
  for(unsigned i=0;i<4;++i){p[i]={};q[i]={};p[i].mTime=q[i].mTime=float(i+2);
    p[i].mValue[0]=xs[i]*distanceScale;p[i].mValue[1]=ys[i];p[i].mValue[2]=zs[i]*distanceScale;
    quat r=angleAxis(float((i+1)*30)*0.0174532925199433f,vec3(0,1,0));
    q[i].mValue[0]=r.x;q[i].mValue[1]=r.y;q[i].mValue[2]=r.z;q[i].mValue[3]=r.w;
  }
  auto& h=clip[2].GetPositionTrack();h.Resize(2);h[0]={};h[1]={};
  h[0].mTime=2;h[1].mTime=5;h[0].mValue[0]=arm;h[1].mValue[0]=arm+1;
  clip.RecalculateDuration();return clip;
}
