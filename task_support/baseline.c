#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/reverb.h"
int main(void) {
    sf_reverb_state_st *state = calloc(1, sizeof(*state));
    sf_sample_st *input = calloc(4096, sizeof(*input));
    sf_sample_st *output = calloc(4096, sizeof(*output));
    if (!state || !input || !output) return 1;
    sf_presetreverb(state, 44100, SF_REVERB_PRESET_DEFAULT);
    input[0].L = 0.8f;
    input[9].R = -0.3f;
    sf_reverb_process(state, 4096, input, output);
    double tail = 0;
    for (int i = 0; i < 4096; ++i) {
        if (!isfinite(output[i].L) || !isfinite(output[i].R)) return 2;
        if (i > 1000) tail += fabs(output[i].L) + fabs(output[i].R);
    }
    free(state);
    free(input);
    free(output);
    if (tail < 0.001) return 3;
    puts("sndfilter baseline reverb-impulse frames=4096 tail=1");
}
