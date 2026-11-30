////////////////////////////////////////////////////////////////////////////
//                           **** ADPCM-XQ ****                           //
//                  Xtreme Quality ADPCM Encoder/Decoder                  //
//                    Copyright (c) 2024 David Bryant.                    //
//                          All Rights Reserved.                          //
//      Distributed under the BSD Software License (see license.txt)      //
////////////////////////////////////////////////////////////////////////////

// Demonstration of the optional joint stereo beam search. Generates 65 frames
// of stereo PCM, encodes them with width=8 / depth=3 / side_weight=4 into a
// single standard raw 4-bit IMA-ADPCM block, and writes that block to the path
// given on the command line. The file has no header and can be decoded by any
// stock IMA-ADPCM decoder that accepts raw stereo blocks (the library's own
// adpcm_decode_block() is used by the accompanying check program).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adpcm-lib.h"

#define FRAMES 65

int main (int argc, char **argv)
{
    int16_t pcm [FRAMES * 2];
    uint8_t block [128];
    size_t bytes = 0;
    void *ctx;
    FILE *out;
    int i;

    if (argc != 2) {
        fprintf (stderr, "usage: %s output.ima\n", argv [0]);
        return 1;
    }

    for (i = 0; i < FRAMES; ++i) {
        pcm [i * 2]     = (int16_t) ((i * 997 % 20001) - 10000);
        pcm [i * 2 + 1] = (int16_t) ((i * 313 % 16001) - 8000);
    }

    ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);

    if (!ctx) {
        fprintf (stderr, "could not create ADPCM context\n");
        return 1;
    }

    if (!adpcm_set_stereo_beam (ctx, 8, 3, 4)) {
        fprintf (stderr, "adpcm_set_stereo_beam() rejected the parameters\n");
        return 1;
    }

    if (!adpcm_encode_block (ctx, block, &bytes, pcm, FRAMES) ||
        bytes != (size_t) adpcm_sample_count_to_block_size (FRAMES, 2, 4)) {
        fprintf (stderr, "encoding failed\n");
        return 1;
    }

    adpcm_free_context (ctx);

    if (!(out = fopen (argv [1], "wb")) || fwrite (block, 1, bytes, out) != bytes) {
        fprintf (stderr, "could not write %s\n", argv [1]);
        return 1;
    }

    fclose (out);
    printf ("wrote %zu raw IMA-ADPCM bytes (%d stereo frames) to %s\n", bytes, FRAMES, argv [1]);
    return 0;
}
