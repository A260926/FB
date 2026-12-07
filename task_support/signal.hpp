#pragma once
#include "soloud.h"
#include <cstdint>
struct Signal : SoLoud::AudioSource {
    static float value(uint64_t n, unsigned c) { return (int((n*17+c*53)%251)-125)*0.0002f; }
    uint64_t readFrames=0; unsigned instances=0;
    struct Instance : SoLoud::AudioSourceInstance {
        Signal& parent; uint64_t at=0;
        Instance(Signal& p):parent(p) { ++p.instances; }
        unsigned getAudio(float* out,unsigned n,unsigned stride) override {
            for(unsigned c=0;c<mChannels;++c)for(unsigned i=0;i<n;++i)out[c*stride+i]=Signal::value(at+i,c);
            at+=n;parent.readFrames+=n;return n;
        }
        bool hasEnded() override { return false; }
    };
    Signal(unsigned rate=48000,unsigned channels=2) { mBaseSamplerate=float(rate);mChannels=channels; }
    SoLoud::AudioSourceInstance* createInstance() override { return new Instance(*this); }
};
struct HistoryFilter : SoLoud::Filter {
    unsigned instances=0; uint64_t frames=0;
    struct Instance : SoLoud::FilterInstance {
        HistoryFilter& p; float history[8]{};
        Instance(HistoryFilter& f):p(f) { ++p.instances; }
        void filter(float* b,unsigned n,unsigned stride,unsigned channels,float,double) override {
            for(unsigned c=0;c<channels;++c)for(unsigned i=0;i<n;++i){history[c]=0.5f*history[c]+0.5f*b[c*stride+i];b[c*stride+i]=history[c];}
            p.frames+=n;
        }
    };
    SoLoud::FilterInstance* createInstance() override { return new Instance(*this); }
};
