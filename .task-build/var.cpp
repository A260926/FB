#include "yocto/yocto_svgf.h"
#include <cmath>
#include <cstdio>
using namespace yocto;
int main() {
  const int W = 13, H = 13;
  svgf_settings s; s.iterations = 2;
  const float levels[4] = {1,2,3,4};
  svgf_filter filter;
  svgf_result last;
  for (int f=0;f<4;++f) {
    svgf_frame fr; fr.width=W; fr.height=H; fr.sequence=f;
    size_t n=(size_t)W*H;
    fr.radiance.assign(n,{levels[f],levels[f],levels[f]});
    fr.albedo.assign(n,{1,1,1}); fr.normal.assign(n,{0,0,1});
    fr.depth.assign(n,1.f); fr.previous_depth.assign(n,1.f);
    fr.previous_pixel.resize(n); fr.instance.assign(n,0);
    for (int j=0;j<H;++j) for(int i=0;i<W;++i) fr.previous_pixel[j*W+i]={(float)i,(float)j};
    last = filter.resolve(fr,s);
    printf("f=%d hcenter=%d m1=%.8f m2=%.8f varCenter=%.10f fbCenter=%.8f imgCenter=%.8f\n",
      f, last.history_length[6*W+6], last.moment1[6*W+6], last.moment2[6*W+6],
      last.variance[6*W+6], last.feedback[6*W+6].x, last.image.pixels[6*W+6].x);
  }
  double r=70.0/256.0;
  printf("expected var=%.10f  1.25*r^2=%.10f  r=%.10f\n", 1.25*r*r, 1.25*r*r, r);
  // print variance at layer1 tap positions after final frame
  for (int qy : {2,4,6,8,10}) {
    for (int qx : {2,4,6,8,10}) printf("v[%d,%d]=%.8f ", qx,qy,last.variance[qy*W+qx]);
    printf("\n");
  }
  return 0;
}
