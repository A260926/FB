#include "reverb.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef __APPLE__
#include <libproc.h>
#include <unistd.h>
#endif

static uint64_t retired(void) {
#ifdef __APPLE__
    struct rusage_info_v4 usage;
    if (!proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&usage)) {
        return usage.ri_instructions;
    }
#endif
    return 0;
}

int main(void) {
    sf_reverb_state_st *first = calloc(1, sizeof(*first));
    sf_reverb_state_st *second = calloc(1, sizeof(*second));
    if (!first || !second) return 2;
    sf_presetreverb(first, 48000, SF_REVERB_PRESET_MEDIUMHALL1);
    sf_presetreverb(second, 48000, SF_REVERB_PRESET_MEDIUMHALL1);
    uint64_t peak = 0;
    float maxDelta = 0;
    for (int p = 0; p < 56000; p += 8) {
        sf_sample_st input[8], a[8], b[8];
        for (int j = 0; j < 8; ++j) {
            input[j] = (sf_sample_st){.L = .38f*sinf(.016f*(p+j)), .R = .32f*cosf(.047f*(p+j))};
        }
        uint64_t before = retired();
        sf_reverb_process(first, 8, input, a);
        uint64_t after = retired();
        if (after - before > peak) peak = after - before;
        sf_reverb_process(second, 8, input, b);
        for (int j = 0; j < 8; ++j) {
            maxDelta = fmaxf(maxDelta, fabsf(a[j].L - b[j].L));
            maxDelta = fmaxf(maxDelta, fabsf(a[j].R - b[j].R));
        }
    }
    printf("twin_wet_signal_delta=%.9g\npeak_callback_instructions=%llu\n",
           maxDelta, (unsigned long long)peak);
    free(first);
    free(second);
    return 0;
}
