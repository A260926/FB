#include "src/pathtracer.hxx"
#include "src/vertexcm.hxx"
#include <cstdio>
#include <cmath>
struct P {Vec3f p;const Vec3f& GetPosition()const{return p;}};
struct Q {Vec3f p; int count=0;const Vec3f& GetPosition()const{return p;}void Process(const P&){++count;}};
int main(){
  Scene scene;scene.LoadCornellBox(Vec2i(12,12));
  PathTracer pt(scene,1234); VertexCM vcm(scene,VertexCM::kVcm,0.05f,0.75f,1234);
  pt.mMaxPathLength=6;vcm.mMaxPathLength=6;
  for(int k=0;k<2;++k){pt.RunIteration(k);vcm.RunIteration(k);}
  Framebuffer f,g;pt.GetFramebuffer(f);vcm.GetFramebuffer(g);
  double p=f.TotalLuminance(),v=g.TotalLuminance();if(!std::isfinite(p)||!std::isfinite(v)||p<=0||v<=0)return 2;
  HashGrid grid;grid.Reserve(1);std::vector<P> particles{{Vec3f(0)}};grid.Build(particles,1);Q query{Vec3f(0)};grid.Process(particles,query);if(query.count<1)return 3;
  // The count is an observation of the starting source, not a target compatibility assertion.
  std::printf("HASHGRID_OBSERVATION one_particle_visits=%d\n",query.count);
  std::printf("CPU_BASELINE_COMPLETE pixels=144 iterations=2 pt_luminance=%.9f vcm_luminance=%.9f\n",p,v);return 0;
}
