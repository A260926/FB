/*
 * Minimal bridge encoder example: build a non-zero PCM fragment, encode it with
 * adpcm_encode_bridge() so that a standard decoder lands on a chosen endpoint,
 * then decode the resulting block with the production decoder and verify both the
 * endpoint and the exact SSE.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adpcm-lib.h"

int main (void)
{
    enum { FRAMES = 12, INITIAL_INDEX = 9 };
    int16_t pcm[FRAMES], decoded[4 + 4 * ((FRAMES - 1 + 7) / 8) / 4 * 8 + 1];
    uint8_t block[4 + 4 * ((FRAMES - 1 + 7) / 8)];
    adpcm_bridge_result result;
    int i, status, samples, index, fail = 0;
    int32_t predictor;
    uint64_t sse = 0;

    // a non-zero fragment with a mix of slopes and a little clipping headroom

    for (i = 0; i < FRAMES; i++) {
        pcm[i] = (int16_t) (((i * 1709) % 6001) - 3000);
        if (i & 1) pcm[i] = (int16_t) -pcm[i] / 3;
    }

    // choose a reachable endpoint by walking an arbitrary codeword sequence

    {
        static const uint16_t steps[89] = {
            7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
            34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
            157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
            724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
            3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
            15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
        };
        static const int changes[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

        predictor = pcm[0];
        index = INITIAL_INDEX;

        for (i = 0; i < FRAMES - 1; i++) {
            int nibble = (i * 7 + 2) & 15;
            int32_t step = steps[index], delta = step >> 3;

            if (nibble & 1) delta += step >> 2;
            if (nibble & 2) delta += step >> 1;
            if (nibble & 4) delta += step;

            if (nibble & 8) predictor -= delta;
            else predictor += delta;

            index += changes[nibble & 7];
            if (index < 0) index = 0; else if (index > 88) index = 88;
            if (predictor < -32768) predictor = -32768;
            else if (predictor > 32767) predictor = 32767;
        }
    }

    memset (block, 0xa5, sizeof (block));
    result.bytes = 0;
    result.sse = 0;

    status = adpcm_encode_bridge (block, sizeof (block), pcm, FRAMES, INITIAL_INDEX,
        (int16_t) predictor, index, 6000000, &result);

    if (status != ADPCM_BRIDGE_OK) {
        printf ("BRIDGE_EXAMPLE_FAIL status=%d\n", status);
        return 1;
    }

    if (result.bytes != sizeof (block))
        fail = 1;

    // decode with the production decoder and verify the endpoint and the SSE

    samples = adpcm_decode_block (decoded, block, result.bytes, 1);

    if (samples != 1 + (int) ((sizeof (block) - 4) / 4) * 8)
        fail = 1;

    if (decoded[0] != pcm[0] || decoded[FRAMES - 1] != (int16_t) predictor)
        fail = 1;

    for (i = 1; i < FRAMES; i++) {
        int64_t err = (int64_t) pcm[i] - decoded[i];
        sse += (uint64_t) (err * err);
    }

    if (sse != result.sse)
        fail = 1;

    if (fail)
        return 1;

    printf ("BRIDGE_EXAMPLE_OK\n");
    fprintf (stderr, "BRIDGE_EXAMPLE_DETAIL frames=%d bytes=%zu sse=%llu endpoint=%d\n",
        FRAMES, result.bytes, (unsigned long long) result.sse, (int) predictor);

    return 0;
}
