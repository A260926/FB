#include "src/photon_budget.hxx"
#include "src/vertexcm.hxx"
#include <cmath>
#include <cstdio>
int main(){
  if(std::abs(PhotonInclusionScale(5,2)-2.5)>1e-12)return 71;
  Scene scene;scene.LoadCornellBox(Vec2i(8,8));
  VertexCM renderer(scene,VertexCM::kVcm,0.05f,0.75f,1234);renderer.mMaxPathLength=5;
  renderer.SetPhotonBudget(2,91);renderer.RunIteration(0);auto stats=renderer.GetPhotonBudgetStats();
  if(stats.capacity!=2||stats.kept>2||stats.seen==0||stats.generatedPaths!=64||stats.replayedPaths!=64||stats.pathEndEntries!=0)return 72;
  if(stats.peakLiveVertices>2*2+2*5+8||!(stats.inclusionProbability>0&&stats.inclusionProbability<=1))return 73;
  Framebuffer f;renderer.GetFramebuffer(f);double lum=f.TotalLuminance();if(!std::isfinite(lum)||lum<=0)return 74;
  std::printf("BUDGET_API_COMPLETE kept=%llu seen=%llu luminance=%.9f\n",(unsigned long long)stats.kept,(unsigned long long)stats.seen,lum);return 0;
}
