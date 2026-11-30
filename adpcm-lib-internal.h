////////////////////////////////////////////////////////////////////////////
//                           **** ADPCM-XQ ****                           //
//                  Xtreme Quality ADPCM Encoder/Decoder                  //
//                    Copyright (c) 2024 David Bryant.                    //
//                          All Rights Reserved.                          //
//      Distributed under the BSD Software License (see license.txt)      //
////////////////////////////////////////////////////////////////////////////

// Internals shared between adpcm-lib.c (the classic encoder/decoder) and
// adpcm-stereo.c (the optional joint stereo beam search). Nothing in this
// header is part of the public API; consumers include adpcm-lib.h instead.

#ifndef ADPCMLIB_INTERNAL_H_
#define ADPCMLIB_INTERNAL_H_

#include "adpcm-lib.h"

#define NOISE_SHAPING_ENABLED   (NOISE_SHAPING_DYNAMIC | NOISE_SHAPING_STATIC)

#define CLIP(data, min, max) \
if ((data) > (max)) data = max; \
else if ((data) < (min)) data = min;

/* step table */
static const uint16_t step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14,
    16, 17, 19, 21, 23, 25, 28, 31,
    34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658,
    724, 796, 876, 963, 1060, 1166, 1282, 1411,
    1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
    3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767
};

/* step index table for 4-bit ADPCM */
static const int index_table[] = {
    /* adpcm data size is 4 */
    -1, -1, -1, -1, 2, 4, 6, 8
};

struct adpcm_channel {
    int32_t pcmdata;                        // current PCM value
    int32_t shaping_weight, error;          // for noise shaping
    int8_t index;                           // current index into step size table
};

struct adpcm_context {
    struct adpcm_channel channels [2];
    int num_channels, sample_rate, config_flags;
    int16_t *dynamic_shaping_array, last_shaping_weight;
    int static_shaping_weight;

    // Optional joint stereo beam search (see adpcm-stereo.c). "beam" is NULL
    // when the feature is off; the function pointers are installed by
    // adpcm-stereo.c so adpcm-lib.c never needs a link-time reference to that
    // translation unit. beam_release frees the workspace and is invoked from
    // adpcm_free_context().
    void *beam;
    void (*beam_encode) (struct adpcm_context *pcnxt, uint8_t *outbuf, size_t *outbufsize,
        const int16_t *inbuf, int inbufcount);
    void (*beam_release) (void *beam);
};

/* Apply noise-shaping to the supplied sample value using the shaping_weight
 * and accumulated error term stored in the adpcm_channel structure. Note that
 * the error term in the structure is updated, but won't be "correct" until the
 * final re-quantized sample value is added to it (and of course we don't know
 * that value yet).
 */

static inline int32_t noise_shape (struct adpcm_channel *pchan, int32_t sample)
{
    int32_t temp = -((pchan->shaping_weight * pchan->error + 512) >> 10);

    if (pchan->shaping_weight < 0 && temp) {
        if (temp == pchan->error)
            temp = (temp < 0) ? temp + 1 : temp - 1;

        pchan->error = -sample;
        sample += temp;
    }
    else
        pchan->error = -(sample += temp);

    return sample;
}

/* Apply one standard 4-bit IMA-ADPCM nibble to the supplied channel state and
 * return the quantization error (reconstructed value minus the possibly
 * noise-shaped target). This is the exact reconstruction / index update /
 * shaping-error sequence used by the production encoder, and it is shared by
 * the joint stereo beam search so that trial paths and committed samples can
 * never drift apart.
 */

static inline int32_t adpcm_ima_apply_4bit (struct adpcm_channel *pchan, int nibble,
    int32_t raw_sample, int shaping_enabled)
{
    int32_t csample = raw_sample;
    uint16_t step = step_table [pchan->index];
    uint16_t trial_delta = (step >> 3);

    if (shaping_enabled)
        csample = noise_shape (pchan, raw_sample);

    if (nibble & 1) trial_delta += (step >> 2);
    if (nibble & 2) trial_delta += (step >> 1);
    if (nibble & 4) trial_delta += step;

    if (nibble & 8)
        pchan->pcmdata -= trial_delta;
    else
        pchan->pcmdata += trial_delta;

    CLIP(pchan->pcmdata, -32768, 32767);

    pchan->index += index_table [nibble & 0x07];
    CLIP(pchan->index, 0, 88);

    if (shaping_enabled)
        pchan->error += pchan->pcmdata;

    return pchan->pcmdata - csample;
}

#endif /* ADPCMLIB_INTERNAL_H_ */
