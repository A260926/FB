#include "signal.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace SoLoud;
static void close(double a,double b,double eps=1e-7){assert(std::abs(a-b)<eps);}
static std::vector<float> nested(bool fragmented) {
    Signal signal(22050);HistoryFilter filter;signal.setFilter(0,&filter);
    Bus outer,inner;outer.mBaseSamplerate=44100;inner.mBaseSamplerate=32000;
    Soloud engine;assert(engine.init(0,Soloud::NULLDRIVER,48000,512,2)==SO_NO_ERROR);
    engine.setPostClipScaler(1);engine.setMainResampler(Soloud::RESAMPLER_POINT);
    outer.setResampler(Soloud::RESAMPLER_POINT);inner.setResampler(Soloud::RESAMPLER_POINT);
    auto a=engine.play(outer);auto b=outer.play(inner);auto h=inner.play(signal);
    engine.setPanAbsolute(a,1,1);engine.setPanAbsolute(b,1,1);engine.setPanAbsolute(h,1,1);
    std::vector<float> warm(2048);engine.mix(warm.data(),1024);
    std::vector<float> out(4096);unsigned at=0,k=0;const unsigned chunks[]={1,7,257};
    while(at<2048){unsigned n=fragmented?chunks[k++%3]:2048;if(n>2048-at)n=2048-at;engine.mix(out.data()+2*at,n);at+=n;}
    close(engine.getStreamTime(h),3072.0/48000,2e-7);
    assert(engine.isValidVoiceHandle(h)&&signal.instances==1&&filter.instances==1);
    assert(signal.readFrames>=1024&&signal.readFrames%512==0&&filter.frames==signal.readFrames);
    bool nonzero=false;for(auto x:out){assert(std::isfinite(x));nonzero|=x!=0;}assert(nonzero);
    engine.deinit();return out;
}
int main(){
    Signal signal;Soloud engine;assert(engine.init(0,Soloud::NULLDRIVER,48000,512,2)==SO_NO_ERROR);
    engine.setPostClipScaler(1);engine.setMainResampler(Soloud::RESAMPLER_POINT);
    auto h=engine.play(signal);engine.setPanAbsolute(h,1,1);
    std::vector<float> warm(1026);engine.mix(warm.data(),513);std::vector<float> out(514);engine.mix(out.data(),257);
    for(unsigned i=0;i<257;++i)for(unsigned c=0;c<2;++c)close(out[i*2+c],Signal::value(513+i,c),1e-6);
    close(engine.getStreamTime(h),770.0/48000);assert(signal.instances==1&&signal.readFrames==1024);
    auto before=engine.getStreamTime(h);engine.setPause(h,true);engine.mix(out.data(),257);close(engine.getStreamTime(h),before);
    engine.setPause(h,false);engine.setDelaySamples(h,13);engine.mix(out.data(),29);
    for(unsigned i=0;i<13;++i)assert(out[i*2]==0&&out[i*2+1]==0);
    for(unsigned i=13;i<29;++i)close(out[i*2],Signal::value(770+i-13,0),1e-6);
    puts("BASELINE_DIRECT_PCM_CLOCK_DELAY");engine.deinit();
    auto a=nested(false),b=nested(true);assert(a.size()==b.size());
    for(unsigned i=0;i<a.size();++i)close(a[i],b[i],1e-6);
    puts("BASELINE_NESTED_BUSES_FILTER_CACHE");return 0;
}
