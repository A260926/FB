#include "z_libpd.h"
#include <stdio.h>
#include <unistd.h>

static void p(const char *m) { fputs(m, stderr); fflush(stderr); }

int main(int argc, char **argv) {
    p("stage: start\n");
    libpd_init();
    p("stage: libpd_init ok\n");
    int rc = libpd_init_audio(0, 2, 48000);
    fprintf(stderr, "stage: init_audio rc=%d block=%d\n", rc, libpd_blocksize());
    fflush(stderr);
    void *patch = libpd_openfile("probe.pd", "task_baseline");
    fprintf(stderr, "stage: openfile -> %p\n", patch);
    fflush(stderr);
    if (!patch) return 3;
    libpd_start_message(1);
    libpd_add_float(1);
    rc = libpd_finish_message("pd", "dsp");
    fprintf(stderr, "stage: dsp msg rc=%d\n", rc);
    fflush(stderr);
    libpd_float("probe-ramp", 0.25f);
    p("stage: sent float\n");
    float out[256] = {0};
    for (int i = 0; i < 4; ++i) {
        rc = libpd_process_float(1, NULL, out);
        fprintf(stderr, "stage: process %d rc=%d out0=%.6f\n", i, rc, out[0]);
        fflush(stderr);
    }
    libpd_closefile(patch);
    p("stage: done\n");
    return 0;
}
