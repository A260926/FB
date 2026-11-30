/*
 *  TwoLAME: an optimized MPEG Audio Layer Two encoder
 *
 *  Copyright (C) 2001-2004 Michael Cheng
 *  Copyright (C) 2004-2018 The TwoLAME Project
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2.1 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */

/*
 * Example: encode continuous synthetic stereo PCM to MP2 with causal
 * subband noise shaping enabled (beta = 0.75).  The output path is the
 * single command line argument.
 */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "twolame.h"

#define SAMPLE_RATE     44100
#define NUM_CHANNELS    2
#define BITRATE_KBPS    128
#define NUM_FRAMES      4
#define NOISE_BETA      0.75
#define MP2_BUF_SIZE    (16384)

#ifndef PI
#define PI 3.14159265358979
#endif

static short synth_sample(int channel, long index)
{
    /* Continuous, non-silent waveform: two partials per channel. */
    double t = (double) index / (double) SAMPLE_RATE;
    double v;
    if (channel == 0)
        v = 0.45 * sin(2.0 * PI * 440.0 * t) + 0.20 * sin(2.0 * PI * 1320.0 * t);
    else
        v = 0.40 * sin(2.0 * PI * 554.0 * t + 0.6)
            - 0.18 * sin(2.0 * PI * 1760.0 * t);
    if (v > 1.0)
        v = 1.0;
    if (v < -1.0)
        v = -1.0;
    return (short) (v * 32767.0);
}

int main(int argc, char **argv)
{
    twolame_options *opts;
    FILE *outfile;
    short pcm[TWOLAME_SAMPLES_PER_FRAME * NUM_CHANNELS];
    unsigned char mp2[MP2_BUF_SIZE];
    int frame, total_bytes = 0, frames_written = 0;

    if (argc != 2) {
        fprintf(stderr, "usage: %s <output.mp2>\n", argv[0]);
        return 2;
    }

    opts = twolame_init();
    if (opts == NULL) {
        fprintf(stderr, "twolame_init failed\n");
        return 1;
    }
    if (twolame_set_num_channels(opts, NUM_CHANNELS) != 0
        || twolame_set_in_samplerate(opts, SAMPLE_RATE) != 0
        || twolame_set_out_samplerate(opts, SAMPLE_RATE) != 0
        || twolame_set_bitrate(opts, BITRATE_KBPS) != 0
        || twolame_set_mode(opts, TWOLAME_JOINT_STEREO) != 0
        || twolame_set_error_protection(opts, 1) != 0
        || twolame_set_verbosity(opts, 0) != 0) {
        fprintf(stderr, "encoder configuration failed\n");
        twolame_close(&opts);
        return 1;
    }
    if (twolame_set_noise_shaping(opts, NOISE_BETA) != 0) {
        fprintf(stderr, "failed to enable noise shaping beta=%.2f\n", NOISE_BETA);
        twolame_close(&opts);
        return 1;
    }
    if (twolame_init_params(opts) != 0) {
        fprintf(stderr, "twolame_init_params failed\n");
        twolame_close(&opts);
        return 1;
    }
    if (twolame_get_noise_shaping(opts) != NOISE_BETA) {
        fprintf(stderr, "noise shaping beta was not retained\n");
        twolame_close(&opts);
        return 1;
    }

    outfile = fopen(argv[1], "wb");
    if (outfile == NULL) {
        fprintf(stderr, "cannot open output file %s\n", argv[1]);
        twolame_close(&opts);
        return 1;
    }

    for (frame = 0; frame < NUM_FRAMES; frame++) {
        long base = (long) frame * TWOLAME_SAMPLES_PER_FRAME;
        int i, n;
        for (i = 0; i < TWOLAME_SAMPLES_PER_FRAME; i++) {
            pcm[2 * i] = synth_sample(0, base + i);
            pcm[2 * i + 1] = synth_sample(1, base + i);
        }

        n = twolame_encode_buffer_interleaved(opts, pcm, TWOLAME_SAMPLES_PER_FRAME,
                                              mp2, sizeof(mp2));
        if (n <= 0) {
            fprintf(stderr, "encoding frame %d failed\n", frame);
            fclose(outfile);
            twolame_close(&opts);
            return 1;
        }
        /* Every encoded frame must start with the MPEG sync word. */
        if (mp2[0] != 0xFF || (mp2[1] & 0xE0) != 0xE0) {
            fprintf(stderr, "frame %d missing MPEG sync\n", frame);
            fclose(outfile);
            twolame_close(&opts);
            return 1;
        }
        if (fwrite(mp2, 1, (size_t) n, outfile) != (size_t) n) {
            fprintf(stderr, "write failed for frame %d\n", frame);
            fclose(outfile);
            twolame_close(&opts);
            return 1;
        }
        total_bytes += n;
        frames_written++;
    }

    /* Flush any buffered samples (no-op here, but exercised for real). */
    int flushed = twolame_encode_flush(opts, mp2, sizeof(mp2));
    if (flushed < 0) {
        fprintf(stderr, "flush failed\n");
        fclose(outfile);
        twolame_close(&opts);
        return 1;
    }
    if (flushed > 0 && fwrite(mp2, 1, (size_t) flushed, outfile) != (size_t) flushed) {
        fprintf(stderr, "flush write failed\n");
        fclose(outfile);
        twolame_close(&opts);
        return 1;
    }
    total_bytes += flushed;

    if (fclose(outfile) != 0) {
        fprintf(stderr, "error closing output file\n");
        twolame_close(&opts);
        return 1;
    }
    twolame_close(&opts);

    if (frames_written < 2 || total_bytes <= 0) {
        fprintf(stderr, "not enough data encoded\n");
        return 1;
    }

    printf("noise_shaping: wrote %d frames, %d bytes, beta=%.2f to %s\n",
           frames_written, total_bytes, NOISE_BETA, argv[1]);
    return 0;
}

/* vim:ts=4:sw=4:nowrap: */
