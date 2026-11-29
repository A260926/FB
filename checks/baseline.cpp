#include "tiny_bvh.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
using namespace tinybvh;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"baseline failed line %d: %s\n",__LINE__,#x); return 1; } } while(0)
int main() {
 bvhvec4 v[3]={bvhvec4(-1,-1,0,0),bvhvec4(1,-1,0,0),bvhvec4(0,1,0,0)};
 BVH b; b.Build(v,1); BVH* bs[]={&b}; BLASInstance in[2];
 in[0].blasIdx=in[1].blasIdx=0; in[0].mask=1;in[1].mask=2;
 in[0].transform[11]=8;in[1].transform[11]=12;
 BVH top;top.Build(in,2,bs,1);Ray r(bvhvec3(.125f,-.25f,0),bvhvec3(0,0,2),10,1);top.Intersect(r);
 CHECK(std::fabs(r.hit.t-4)<1e-6);CHECK(r.hit.prim==0&&r.hit.inst==0);CHECK(std::fabs(r.hit.u-.375)<1e-6&&std::fabs(r.hit.v-.375)<1e-6);
 Ray near(bvhvec3(0,0,0),bvhvec3(0,0,2),3,1);CHECK(!top.IsOccluded(near));near.hit.t=5;CHECK(top.IsOccluded(near));
 bvhdbl3 vd[3]={bvhdbl3(-1,-1,0),bvhdbl3(1,-1,0),bvhdbl3(0,1,0)};
 BVH_Double bd;bd.Build(vd,1);BVH_Double* bds[]={&bd};BLASInstanceEx ins[2];
 for(int i=0;i<2;i++){ins[i].blasIdx=0;ins[i].transform[3]=4096.;ins[i].transform[11]=8+4*i;ins[i].mask=1u<<i;}
 BVH_Double td;td.Build(ins,2,bds,1);RayEx rd(bvhdbl3(4096.125,-.25,0),bvhdbl3(0,0,2),10,2);td.Intersect(rd);
 CHECK(std::fabs(rd.hit.t-6)<1e-12);CHECK(rd.hit.inst==1&&rd.hit.prim==0);CHECK(std::fabs(rd.hit.u-.375)<1e-12&&std::fabs(rd.hit.v-.375)<1e-12);
 RayEx shadow(rd.O,rd.D,5,2);CHECK(!td.IsOccluded(shadow));shadow.hit.t=7;CHECK(td.IsOccluded(shadow));
 std::printf("BASELINE float_hit=4 double_hit=6 bary=.375,.375 mask_instance=1 PASS\n");
 return 0;
}
