/*
 * examples/aac960.c - demonstration of the 960-sample raw AAC-LC mode.
 *
 * Usage: aac960 <output.pcm>
 *
 * Configures a Helix decoder with AACSetRawBlockParamsEx(..., 960) for
 * 48 kHz mono LC, generates six 960-sample raw AUs with the shared C
 * generator (tests/aac960_gen.c), decodes them continuously, performs an
 * AACFlushCodec() mid-stream to demonstrate seek/flush restart, and writes
 * exactly 6 * 960 = 5760 little-endian signed 16-bit PCM samples
 * (11520 bytes) with audible non-zero content.
 *
 * The runner (task_support/run.sh target) deletes any old PCM before
 * invoking this program and checks the length and non-zero content with
 * checks/output_check.c.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aacdec.h"
#include "aac960.h"
#include "../tests/aac960_gen.c"

#define EXAMPLE_FRAMES 6
#define FRAME_SAMPLES  960

static int writeLe16(FILE *f, short sample)
{
    unsigned char b[2];
    unsigned int v = (unsigned int)(short)sample;
    b[0] = (unsigned char)(v & 0xff);          /* little-endian low byte */
    b[1] = (unsigned char)((v >> 8) & 0xff);
    return fwrite(b, 1, 2, f) == 2 ? 0 : -1;
}

int main(int argc, char **argv)
{
    const char *outPath;
    FILE *pcm;
    HAACDecoder d;
    Aac960GenFrame frames[EXAMPLE_FRAMES];
    static signed char q[EXAMPLE_FRAMES][AAC960_FRAME_SAMPLES];
    static const int seq[EXAMPLE_FRAMES]   = { 0, 0, 1, 2, 3, 0 };
    static const int shape[EXAMPLE_FRAMES] = { 0, 0, 0, 0, 0, 1 };
    unsigned char au[AAC960_GEN_MAX_AU_BYTES];
    short out[2048];
    long totalBytes = 0;
    int nonzeroSamples = 0;
    int f;

    if (argc != 2) {
        fprintf(stderr, "usage: %s <output.pcm>\n", argv[0]);
        return 2;
    }
    outPath = argv[1];

    pcm = fopen(outPath, "wb");
    if (!pcm) {
        fprintf(stderr, "cannot open %s for writing\n", outPath);
        return 2;
    }

    d = AACInitDecoder();
    if (!d) {
        fprintf(stderr, "AACInitDecoder failed\n");
        fclose(pcm);
        return 1;
    }
    if (aac960GenConfigure(d, 48000, 1) != 0) {
        fprintf(stderr, "AACSetRawBlockParamsEx(960, 48k mono LC) failed\n");
        AACFreeDecoder(d);
        fclose(pcm);
        return 1;
    }

    /* Six frames spanning long/start/short/stop/long(KBD), all with a
     * deterministic CB1-safe tonal spectrum at a validated unclipped gain. */
    for (f = 0; f < EXAMPLE_FRAMES; f++) {
        memset(&frames[f], 0, sizeof(frames[f]));
        frames[f].rate = 48000;
        frames[f].nChans = 1;
        frames[f].winSeq = seq[f];
        frames[f].winShape = shape[f];
        frames[f].maxSFB = (seq[f] == 2) ? 8 : 16;
        frames[f].sfGroup = 0;
        frames[f].globalGain = 168;
        frames[f].qL = q[f];
        aac960GenTonePattern(q[f], seq[f], 400 + f);
    }

    for (f = 0; f < EXAMPLE_FRAMES; f++) {
        int n = aac960GenBuild(au, sizeof(au), &frames[f]);
        unsigned char *p = au;
        int left = n;
        int rc, i;

        if (n < 0) {
            fprintf(stderr, "generator failed for frame %d\n", f);
            return 1;
        }

        /* Demonstrate flush after the first two continuous frames: the
         * selected 960 frame length is retained and synthesis history is
         * cleared before the transition frames that follow. */
        if (f == 2) {
            if (AACFlushCodec(d) != 0) {
                fprintf(stderr, "AACFlushCodec failed\n");
                return 1;
            }
            printf("example: AACFlushCodec after frame 1; frame length retained=960\n");
        }

        memset(out, 0x55, sizeof(out));
        rc = AACDecode(d, &p, &left, out);
        if (rc != 0 || left != 0) {
            fprintf(stderr, "AACDecode frame %d failed rc=%d left=%d\n", f, rc, left);
            return 1;
        }
        {
            AACFrameInfo info;
            AACGetLastFrameInfo(d, &info);
            if (info.outputSamps != AAC960_FRAME_SAMPLES) {
                fprintf(stderr, "frame %d outputSamps=%d expected 960\n",
                        f, info.outputSamps);
                return 1;
            }
        }
        for (i = 0; i < AAC960_FRAME_SAMPLES; i++) {
            if (out[i] != 0) nonzeroSamples++;
            if (writeLe16(pcm, out[i]) != 0) {
                fprintf(stderr, "PCM write failed\n");
                return 1;
            }
            totalBytes += 2;
        }
        printf("example: decoded frame %d seq=%d shape=%d au=%d bytes -> 960 samples\n",
               f, seq[f], shape[f], n);
    }

    if (fclose(pcm) != 0) {
        fprintf(stderr, "close failed\n");
        return 1;
    }
    AACFreeDecoder(d);

    if (totalBytes != (long)EXAMPLE_FRAMES * FRAME_SAMPLES * 2) {
        fprintf(stderr, "unexpected PCM size %ld\n", totalBytes);
        return 1;
    }
    if (nonzeroSamples == 0) {
        fprintf(stderr, "PCM contains no non-zero samples\n");
        return 1;
    }
    printf("EXAMPLE_AAC960_OK frames=%d samples=%d pcm_bytes=%ld nonzero_samples=%d path=%s\n",
           EXAMPLE_FRAMES, EXAMPLE_FRAMES * FRAME_SAMPLES, totalBytes,
           nonzeroSamples, outPath);
    return 0;
}
