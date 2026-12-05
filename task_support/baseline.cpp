#include "signalsmith-stretch.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
using Audio=std::vector<std::vector<double>>;
static void check(bool ok) {if(!ok) std::abort();}
static Audio render(const Audio &input,bool split,int outputHop=320) {
 signalsmith::stretch::SignalsmithStretch<double> s(73L);
 s.configure((int)input.size(),1024,256,split);
 const int n=input[0].size(), chunks=n/256;
 Audio out(input.size(),std::vector<double>(chunks*outputHop+1024));
 std::vector<const double*> ip(input.size()); std::vector<double*> op(input.size());
 for(int j=0;j<chunks;++j){for(size_t c=0;c<input.size();++c){ip[c]=input[c].data()+j*256;op[c]=out[c].data()+j*outputHop;} s.process(ip.data(),256,op.data(),outputHop);}
 for(size_t c=0;c<input.size();++c)op[c]=out[c].data()+chunks*outputHop;
 s.flush(op.data(),1024,256.0/outputHop);
 for(auto &channel:out)for(double v:channel)check(std::isfinite(v));
 return out;
}
int main() {
 const int n=32768; Audio a(1,std::vector<double>(n)),b=a,mix=a;
 for(int i=0;i<n;++i){double t=i/48000.0; a[0][i]=.23*std::sin(2*M_PI*437*t)*(.65+.3*std::sin(2*M_PI*3*t)); b[0][i]=.17*std::sin(2*M_PI*731*t+.4)+.05*std::cos(2*M_PI*997*t);mix[0][i]=a[0][i]+b[0][i];}
 for(bool split:{false,true}){
 auto ar=render(a,split),br=render(b,split),mr=render(mix,split);
 Audio stereo{a[0],b[0]}; auto cr=render(stereo,split);
 double independent=0,channel=0,energy=0;
 for(size_t i=2048;i+2048<mr[0].size();++i){independent=std::max(independent,std::abs(ar[0][i]+br[0][i]-mr[0][i]));channel=std::max(channel,std::abs(cr[0][i]+cr[1][i]-mr[0][i]));energy+=mr[0][i]*mr[0][i];}
 check(independent>1e-4 && channel>1e-4 && energy>1);
 auto repeat=render(mix,split);check(repeat==mr);
 std::printf("BASELINE split=%d independent_error=%.9g channel_error=%.9g mix_energy=%.9g\n",split,independent,channel,energy);
 }
 Audio zero(2,std::vector<double>(4096));auto zr=render(zero,false,256);for(auto &c:zr)for(double x:c)check(std::abs(x)<1e-12);
 std::puts("STEMS_BASELINE_OK numeric=independent,multichannel,repeat,silence");
}
