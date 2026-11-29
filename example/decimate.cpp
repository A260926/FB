#include "AudioOutputFilterDecimate.h"
#include "AudioOutputFilterBiquad.h"
#include <cassert>
#include <cstdio>
struct Output : AudioOutput {
    int frames = 0, left = 0, right = 0;
    bool refuse = false;
    bool refused = false;
    bool ConsumeSample(int16_t *pcm) override {
        if (refuse && frames == 2 && !refused) {
            refused = true;
            return false;
        }
        ++frames;
        left += pcm[0]; right += pcm[1];
        return true;
    }
};

static Output play(bool refuse) {
    Output output;
    output.refuse = refuse;
    const int16_t taps[] = {16384, 8192, 4096};
    AudioOutputFilterDecimate filter(3, taps, 2, 3, &output);
    AudioOutputFilterBiquad upstream(bq_type_lowpass, 0.17f, 0.707f, 0, &filter);
    assert(upstream.SetRate(48000));
    for (int i = 1; i <= 12; i++) {
        int16_t pcm[] = {int16_t(i * 16), int16_t(i * 32)};
        if (!upstream.ConsumeSample(pcm))
            assert(upstream.ConsumeSample(pcm));
    }
    return output;
}

int main() {
    const Output direct = play(false);
    const Output retry = play(true);
    assert(direct.frames == 8 && direct.left > 0 && direct.right > direct.left);
    assert(retry.refused && retry.left > 0 && retry.right > retry.left);
    std::printf("decimator frames_in=12 frames_out=%d sum_l=%d sum_r=%d replay_equal=%s\n",
        direct.frames, direct.left, direct.right,
        (retry.frames == direct.frames && retry.left == direct.left) ? "yes" : "no");
}
