#include "Test.h"
#include <cmath>
#include <cstdio>
#include <vector>
int main(){
  InitializeTest(); const int w=16,h=12; std::vector<float> image(w*h*4,0);
  UpdateTest(0,0,w,h,0); int rays=0; DrawTest(0,0,w,h,image.data(),rays,0);
  double sum=0; for(int i=0;i<w*h;++i)for(int c=0;c<3;++c){double v=image[4*i+c]; if(!std::isfinite(v)||v<0)return 2;sum+=v;}
  ShutdownTest(); if(rays<=w*h||sum<=0)return 3;
  std::printf("CPU_BASELINE_COMPLETE pixels=%d rays=%d linear_sum=%.9f\n",w*h,rays,sum); return 0;
}
