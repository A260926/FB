#include "soloud.h"
#include "soloud_bus.h"
#include <cmath>
#include <iostream>
class TonePlayer : public SoLoud::AudioSourceInstance {
    unsigned pos = 0;
public:
    unsigned getAudio(float *out, unsigned n, unsigned) override {
        for (unsigned k = 0; k < n; ++k) out[k] = (pos++ % 41 < 20 ? 0.25f : -0.25f);
        return n;
    }
    bool hasEnded() override { return false; }
};
class Tone : public SoLoud::AudioSource {
public:
    SoLoud::AudioSourceInstance *createInstance() override { return new TonePlayer; }
};
int main() {
    SoLoud::Soloud engine;
    SoLoud::Bus bus;
    Tone tone;
    if (engine.init(0, SoLoud::Soloud::NULLDRIVER, 44100, 1024, 2)) return 1;
    if (!engine.play(bus) || !bus.play(tone)) return 2;
    float samples[514];
    engine.mix(samples, 257);
    double energy = 0;
    for (float s : samples) energy += s * s;
    if (!std::isfinite(energy) || energy < 0.1) return 3;
    engine.deinit();
    std::cout << "soloud baseline offline-bus mixed=257\n";
}
