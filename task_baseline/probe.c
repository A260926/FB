#include "z_libpd.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>

int main(void) {
    libpd_init();
    const int n = libpd_blocksize();
    float out[256] = {0};
    assert(n > 0 && n <= 256);
    assert(libpd_init_audio(0, 1, 48000) == 0);
    void *patch = libpd_openfile("probe.pd", "task_baseline");
    assert(patch != NULL);
    libpd_start_message(1);
    libpd_add_float(1);
    libpd_finish_message("pd", "dsp");
    assert(libpd_float("probe-ramp", 0.25f) == 0);
    for (int i = 0; i < 4; ++i) assert(libpd_process_float(1, NULL, out) == 0);
    for (int i = 0; i < n; ++i) assert(fabsf(out[i] - 0.25f) < 1e-7f);
    libpd_closefile(patch);
}
