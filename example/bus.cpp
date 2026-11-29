#include "Multi_Buffer.h"
#include <algorithm>
#include <cassert>
#include <cstdio>

int main() {
    Stereo_Buffer bus;
    assert(!bus.set_sample_rate(48000));
    bus.clock_rate(48000);
    Blip_Synth<blip_good_quality, 8192> synth;
    synth.volume(0.6);
    synth.offset(4, 4000, bus.center());
    synth.offset(9, 2000, bus.left());
    synth.offset(18, -2000, bus.left());
    synth.offset(23, -4000, bus.center());
    bus.left()->set_modified();
    bus.end_frame(64);
    blip_sample_t output[128];
    assert(bus.read_samples(output, 128) == 128);
    unsigned active = 0, asym = 0;
    for (int i = 0; i < 128; i += 2) {
        active += output[i] != 0 || output[i + 1] != 0;
        asym += output[i] != output[i + 1];
    }
    assert(active && asym);
    std::printf("stereo bus frames=64 nonzero=%u asymmetric=%u\n", active, asym);
}
