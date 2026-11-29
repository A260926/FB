#include "Mesh2D.h"
#include "Delay.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
static std::vector<double> render(bool chunks) {
 const int N=4096;stk::Mesh2D mesh(6,5);mesh.setInputPosition(0.4,0.4);mesh.setDecay(0.98);mesh.noteOn(220,0.2);
 std::vector<double> out(N);int pos=0,turn=0;int sizes[]={1,16,3,127,9};
 while(pos<N) {int n=chunks?std::min(sizes[turn++%5],N-pos):1;if(chunks){stk::StkFrames f(-9.0,n,3);mesh.tick(f,1);for(int i=0;i<n;++i){assert(f(i,0)==-9 && f(i,2)==-9);out[pos+i]=f(i,1);}}else out[pos]=mesh.tick();pos+=n;}
 mesh.clear();for(int i=0;i<64;++i)assert(mesh.tick()==0);
 return out;
}
int main(){
 stk::Stk::setSampleRate(48000);auto a=render(false),b=render(true);double e=0,err=0;
 for(size_t i=0;i<a.size();++i){assert(std::isfinite(a[i]));e+=a[i]*a[i];err=std::max(err,std::abs(a[i]-b[i]));}
 assert(e>1e-8 && e<100);assert(err<1e-12);
 stk::Delay delay(3,8);for(int i=0;i<10;++i){double v=delay.tick(i==0?1:0);assert(v==(i==3?1:0));}
 stk::OnePole filter(0.05);filter.setGain(0.98);double y=filter.tick(1);assert(std::abs(y-0.931)<1e-14);assert(std::abs(filter.tick(0)-0.04655)<1e-14);
 std::printf("BASELINE_MESH energy=%.12g split_error=%.12g delay=3 onepole=%.12g COMPLETE\n",e,err,y);
}
