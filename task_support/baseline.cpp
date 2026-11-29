#include "signalsmith-basics/crunch.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
static std::vector<std::vector<double>> render(bool chunks) {
 const int N=4096;
 signalsmith::basics::CrunchDouble fx(false);
 fx.drive=3; fx.fuzz=0.3; fx.toneHz=3000; fx.cutHz=60; fx.outGain=0.8;
 assert(fx.configure(48000,N,3));
 std::vector<std::vector<double>> in(3,std::vector<double>(N)),out=in;
 for(int i=0;i<N;++i) {in[0][i]=0.2*std::sin(i*0.137)+0.11*std::cos(i*0.031);in[1][i]=in[0][i];}
 int pos=0, turn=0; int sizes[]={1,17,63,2,251,11};
 while(pos<N) {int n=chunks?std::min(sizes[turn++%6],N-pos):N;const double *a[]={in[0].data()+pos,in[1].data()+pos,in[2].data()+pos};double *b[]={out[0].data()+pos,out[1].data()+pos,out[2].data()+pos};fx.process(a,b,n);pos+=n;}
 return out;
}
int main() {
 auto a=render(false), b=render(true);double e=0,err=0,stereo=0,silent=0;
 for(size_t i=0;i<a[0].size();++i) {assert(std::isfinite(a[0][i]));e+=a[0][i]*a[0][i];stereo=std::max(stereo,std::abs(a[0][i]-a[1][i]));silent=std::max(silent,std::abs(a[2][i]));for(int c=0;c<3;++c)err=std::max(err,std::abs(a[c][i]-b[c][i]));}
 assert(e>1 && e<10000);assert(stereo<1e-12);assert(silent<1e-12);assert(err<1e-9);
 std::printf("BASELINE_CRUNCH energy=%.12g split_error=%.12g stereo_error=%.12g silent=%.12g COMPLETE\n",e,err,stereo,silent);
}
