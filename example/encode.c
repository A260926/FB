#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#define MINIH264_IMPLEMENTATION
#include "../minih264e.h"
int main(void) {
    H264E_create_param_t settings = {0};
    settings.width = settings.height = 32;
    settings.gop = 16;
    settings.const_input_flag = 1;
    settings.max_long_term_reference_frames = 2;
    H264E_run_param_t run = {0};
    run.qp_min = run.qp_max = 28;
    int p, s, length;
    assert(H264E_sizeof(&settings, &p, &s) == 0);
    H264E_persist_t *encoder = malloc(p);
    H264E_scratch_t *scratch = malloc(s);
    assert(encoder && scratch && H264E_init(encoder, &settings) == 0);
    _Alignas(16) unsigned char y[1024], u[256], v[256];
    for (int i = 0; i < 1024; ++i) y[i] = (i * 13 + i / 32 * 9) % 237 + 8;
    for (int i = 0; i < 256; ++i) { u[i] = 96; v[i] = 150; }
    H264E_io_yuv_t frame = {{y, u, v}, {32, 16, 16}};
    unsigned char *coded;
    assert(H264E_encode(encoder, scratch, &run, &frame, &coded, &length) == 0);
    assert(length > 32 && coded[0] == 0 && coded[1] == 0);
    int idr = 0;
    for (int i = 0; i + 4 < length; ++i)
        if (coded[i] == 0 && coded[i+1] == 0 && coded[i+2] == 1 && (coded[i+3] & 31) == 5)
            ++idr;
    assert(idr == 1);
    puts("h264 32x32 one_idr_slice=verified");
    free(scratch); free(encoder);
}
