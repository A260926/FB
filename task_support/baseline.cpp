#include "signalsmith-stretch.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
int main(){
    constexpr int n=8192,m=12289;
    const double pi=std::acos(-1.0);
    std::vector<double> l(n),r(n),a(m),b(m);
    for(int i=0;i<n;++i){l[i]=0.3*std::sin(2*pi*75*i/n);r[i]=-0.5*l[i];}
    double* in[]={l.data(),r.data()};double* out[]={a.data(),b.data()};
    signalsmith::stretch::SignalsmithStretch<double> stretch(1234);
    stretch.configure(2,1024,256,false);
    assert(stretch.exact(in,n,out,m));
    double energy=0,edge=0,link=0,re=0,im=0;
    for(int i=0;i<m;++i){assert(std::isfinite(a[i])&&std::isfinite(b[i]));energy+=a[i]*a[i];link=std::max(link,std::abs(b[i]+0.5*a[i]));if(i<256||i>=m-256)edge+=a[i]*a[i];}
    for(int i=2048;i<m-2048;++i){double phase=2*pi*75*i/n;re+=a[i]*std::cos(phase);im+=a[i]*std::sin(phase);}
    double rms=std::sqrt(energy/m),amplitude=2*std::hypot(re,im)/(m-4096);
    std::fprintf(stderr,"measured rms=%.9f amplitude=%.9f link=%.9g\n",rms,amplitude,link);
    assert(rms>0.1&&rms<0.4 && amplitude>0.1&&amplitude<0.5 && link<5e-4);
    std::printf("STRETCH_BASELINE frames=%d rms=%.9f amplitude=%.9f stereo_error=%.3g edge_rms=%.9f\n",m,rms,amplitude,link,std::sqrt(edge/512));
}
