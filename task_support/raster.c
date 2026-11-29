#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "libdv/dv.h"

int main(void)
{
    const char *fixtures[] = {"task_support/fixtures/ntsc.dv", "task_support/fixtures/pal.dv"};
    for (int pal = 0; pal < 2; ++pal) {
        const int width = 720, height = pal ? 576 : 480;
        size_t total = (size_t)width * height * 3, stream_size = pal ? 144000 : 120000;
        uint8_t *decoded = calloc(total, 1);
        uint8_t *stream = malloc(stream_size);
        FILE *file = fopen(fixtures[pal], "rb");
        assert(decoded && stream && file);
        assert(fread(stream, 1, stream_size, file) == stream_size);
        assert(fgetc(file) == EOF);
        fclose(file);

        uint8_t *out[] = {decoded};
        int pitch[] = {width * 3};
        dv_decoder_t *dec = dv_decoder_new(0, 0, 0);
        assert(dec && dv_parse_header(dec, stream) >= 0);
        assert(dec->width == width && dec->height == height);
        dv_set_quality(dec, DV_QUALITY_BEST);
        dv_decode_full_frame(dec, stream, e_dv_color_rgb, out, pitch);
        uint64_t sum = 0;
        for (size_t i=0; i<total; ++i)
            sum += decoded[i];
        assert(sum && sum < total * 255);
        size_t left = 3*((size_t)144 * width + 80);
        size_t right = 3*((size_t)144 * width + 640);
        assert(decoded[left] > decoded[right] && decoded[left+2] < decoded[right+2]);
        printf("DV_RASTER_BASELINE %s %dx%d sum=%" PRIu64 "\n", pal ? "PAL" : "NTSC", width, height, sum);
        dv_decoder_free(dec);
        free(stream);
        free(decoded);
    }
}
