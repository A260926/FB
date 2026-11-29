#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "soundpipe.h"
int main(void) {
    sp_data *sp;
    sp_pitchamdf *pitch;
    sp_create(&sp);
    sp_pitchamdf_create(&pitch);
    sp_pitchamdf_init(sp, pitch, 100, 500);
    float hz = 0, rms = 0;
    for (int i = 0; i < 10000; ++i) {
        float x = 0.6f * sin(2 * 3.141592653589793 * 220 * i / sp->sr);
        sp_pitchamdf_compute(sp, pitch, &x, &hz, &rms);
    }
    assert(hz > 210 && hz < 230 && rms > 0.2 && rms < 0.6);
    printf("pitch generated_hz=220 estimate_hz=%.1f rms=%.2f\n", hz, rms);
    sp_pitchamdf_destroy(&pitch);
    sp_destroy(&sp);
}
