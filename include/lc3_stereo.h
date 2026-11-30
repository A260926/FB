/******************************************************************************
 *
 *  Copyright 2022 Google LLC
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at:
 *
 *  http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 ******************************************************************************/

/**
 * Joint stereo decoding of independently encoded LC3 channels
 *
 * --- Non-standard extension ---
 *
 * This module is NOT part of the LC3 / LC3 Plus specifications. It provides
 * a convenience decoder for a stereo pair made of two independently encoded
 * LC3 channels, with a joint packet loss concealment (PLC) strategy: when
 * exactly one channel of a frame is missing, the missing spectrum is partly
 * predicted from the other channel of the same frame, instead of relying
 * only on the past of the concealed channel.
 *
 * --- Compatibility scope ---
 *
 * - The bitstream is unchanged: each channel is a regular LC3 frame,
 *   decodable by any compliant LC3 decoder, and the single channel
 *   interface of `lc3.h` is unaffected.
 *
 * - Whenever a channel is correctly received, its output is bit-exact
 *   identical to the output of `lc3_decode()` on the same stream. Only
 *   concealed frames may differ from the standard PLC.
 *
 * - The configuration range is the plain LC3 one: frame durations of
 *   7.5 ms and 10 ms, bitstream sample rates of 8 to 48 KHz, and the PCM
 *   output upsampling rates supported by `lc3_setup_decoder()`.
 *
 * --- Concealment principle ---
 *
 * While both channels are received, a transfer model is tracked over 8
 * contiguous spectral bands: the per-band means of L^2, R^2 and L*R of the
 * post-TNS/SNS spectra, smoothed over frames. When a single channel is
 * lost, the standard PLC first produces a fallback spectrum (advancing its
 * state as usual); then, per band, when the normalized cross-correlation
 * is high enough, the band is filled with a blend of the fallback spectrum
 * and the other channel spectrum scaled by a least-squares gain. The sign
 * of the gain is preserved, so anti-phase content stays anti-phase.
 *
 */

#ifndef __LC3_STEREO_H
#define __LC3_STEREO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

#include <lc3.h>


/**
 * Handle of a joint stereo decoder context
 */
typedef struct lc3_stereo *lc3_stereo_t;


/**
 * Create a joint stereo decoder context
 * dt_us           Frame duration in us, 7500 or 10000
 * sr_hz           Bitstream sample rate in Hz, 8000 to 48000
 * sr_pcm_hz       Output PCM sample rate in Hz, or 0 to follow `sr_hz`.
 *                 When set, must be one of the LC3 sample rates, greater
 *                 or equal to `sr_hz` (upsampling of the decoded output).
 * return          The decoder context, NULL on invalid configuration
 *                 or memory shortage
 *
 * The context keeps the state of two internal LC3 decoders, plus the
 * cross-channel transfer model used by the joint concealment.
 */
LC3_EXPORT lc3_stereo_t lc3_stereo_create(
    int dt_us, int sr_hz, int sr_pcm_hz);

/**
 * Destroy a joint stereo decoder context
 * ctx             Decoder context, NULL is accepted and does nothing
 */
LC3_EXPORT void lc3_stereo_destroy(lc3_stereo_t ctx);

/**
 * Decode one frame of a stereo pair
 * ctx             Decoder context
 * left,           Bitstream data and size in bytes of the left channel.
 * left_bytes      NULL data with a 0 size indicates a lost packet.
 * right,          Same, for the right channel.
 * right_bytes
 * pcm             Output buffer, interleaved L/R signed 16 bits samples
 * capacity        Capacity of `pcm`, counted in samples per channel
 * concealed       Optional (nullable) output, bit 0 (value 1) is set when
 *                 the left channel has been concealed on this frame,
 *                 bit 1 (value 2) for the right channel
 * return          0: One frame of `lc3_frame_samples(dt_us, sr_pcm_hz)`
 *                 interleaved samples per channel has been written.
 *                 -1: Invalid parameters, nothing has been written and
 *                 the decoder state is left unchanged.
 *
 * A packet with a valid size whose content fails to decode is concealed
 * like a lost packet. The following are errors (return -1, atomically):
 * NULL context or output, insufficient capacity, non-NULL packet with a
 * size outside the valid frame size range, or NULL packet with non-zero
 * size.
 */
LC3_EXPORT int lc3_stereo_decode(lc3_stereo_t ctx,
    const void *left, int left_bytes,
    const void *right, int right_bytes,
    int16_t *pcm, size_t capacity, unsigned *concealed);


/**
 * Read-only observation point, for test builds
 *
 * `lc3_stereo_observe()` is defined as a weak no-op symbol by the library:
 * normal builds register no callback and observe nothing. A test build may
 * provide its own strong definition of the symbol to inspect the internal
 * spectra of the joint decoder. The reported pointers are only valid
 * during the call.
 */

enum lc3_stereo_observe_stage {
    LC3_STEREO_OBSERVE_SNS   = 0, /* Good channel, post TNS/SNS spectrum  */
    LC3_STEREO_OBSERVE_MODEL = 1, /* Transfer model update (double-good) */
    LC3_STEREO_OBSERVE_PLC   = 2, /* Lost channel, fallback PLC spectrum */
    LC3_STEREO_OBSERVE_FILL  = 3, /* Lost channel, final pre-IMDCT one   */
};

struct lc3_stereo_observation {
    int stage;          /* enum lc3_stereo_observe_stage                 */
    int channel;        /* 0: left  1: right  -1: not channel specific   */
    const float *x;     /* Reported spectrum, `ne` coefficients, or NULL */
    int ne;             /* Spectral coefficients at the bitstream rate   */
    float alpha;        /* PLC attenuation of the channel, as updated    */
    unsigned good_pairs;/* Count of double-good frames seen so far       */
    const float *e_l;   /* 8-band transfer model, mean L^2 (zero before  */
    const float *e_r;   /* the first double-good frame): mean R^2 ...    */
    const float *c;     /* ... and mean L*R                              */
};

LC3_EXPORT void lc3_stereo_observe(
    const struct lc3_stereo_observation *obs);


#ifdef __cplusplus
}
#endif

#endif /* __LC3_STEREO_H */
