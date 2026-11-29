#include "signalsmith-loop.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
int main(){std::vector<double> x(4096,0.25),y(37);const double *in[]={x.data()};double*out[]={y.data()};
    signalsmith::stretch::LoopStretch loop(1,512,128);
    assert(loop.setLoop(in,x.size(),6145));loop.render(out,y.size());
    for(double v:y)assert(std::isfinite(v)&&std::abs(v-0.25)<1e-5);
    loop.reset();loop.render(nullptr,0);loop.render(out,y.size());for(double v:y)assert(std::abs(v-0.25)<1e-5);
    std::puts("API_PROBE_COMPLETE");}
