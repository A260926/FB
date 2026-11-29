#include "src/ImprovedModel.h"
#include "src/RKSimulationModel.h"
#include "src/HyperionModel.h"
#include <cstdio>
#include <cmath>
#include <vector>
int main(){
  ImprovedMoog dc(48000); dc.SetCutoff(1000);dc.SetResonance(0);
  std::vector<float> a(16384,0.1f); dc.Process(a.data(),a.size());
  if(!std::isfinite(a.back())||std::abs(a.back()+0.1f)>2e-6f)return 1;
  ImprovedMoog tone(48000);tone.SetCutoff(1400);tone.SetResonance(1.5f);
  double energy=0; std::vector<float>b(4096);
  for(size_t i=0;i<b.size();i++)b[i]=0.2f*std::sin(2*MOOG_PI*440*i/48000);
  tone.Process(b.data(),b.size());
  for(float x:b){if(!std::isfinite(x)||std::abs(x)>2)return 2;energy+=x*x;}
  double rms=std::sqrt(energy/b.size()); if(rms<0.005||rms>0.2)return 3;
  RKSimulationMoog rk(48000);rk.SetCutoff(1000);rk.SetResonance(0.5f);
  std::vector<float>c(2048); c[0]=1;rk.Process(c.data(),c.size());double peak=0;
  for(float x:c){if(!std::isfinite(x))return 4;peak=std::max(peak,double(std::abs(x)));}
  if(peak<1e-5||peak>1)return 5;
  HyperionMoogT<HyperionTanhSat> hyp(48000);hyp.SetCutoff(1200);hyp.SetResonance(0.2f);hyp.SetAdaaEnabled(false);
  std::vector<float>d(2048);d[0]=1;hyp.Process(d.data(),d.size());double hp=0;for(float x:d){if(!std::isfinite(x))return 6;hp=std::max(hp,double(std::abs(x)));}if(hp<1e-6||hp>2)return 7;
  std::printf("HYPERION peak=%.9g finite=1\n",hp);
  std::printf("BASELINE dc=%.9g tone_rms=%.9g rk_peak=%.9g finite=1\n",a.back(),rms,peak);
  return 0;
}
