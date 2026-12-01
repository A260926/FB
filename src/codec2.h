/*---------------------------------------------------------------------------*\

  FILE........: codec2.h
  AUTHOR......: David Rowe
  DATE CREATED: 21 August 2010

  Codec 2 fully quantised encoder and decoder functions.  If you want use
  Codec 2, these are the functions you need to call.

\*---------------------------------------------------------------------------*/

/*
  Copyright (C) 2010 David Rowe

  All rights reserved.

  This program is free software; you can redistribute it and/or modify
  it under the terms of the GNU Lesser General Public License version 2.1, as
  published by the Free Software Foundation.  This program is
  distributed in the hope that it will be useful, but WITHOUT ANY
  WARRANTY; without even the implied warranty of MERCHANTABILITY or
  FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public
  License for more details.

  You should have received a copy of the GNU Lesser General Public License
  along with this program; if not, see <http://www.gnu.org/licenses/>.
*/

#ifndef __CODEC2__
#define __CODEC2__
#include <codec2/version.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CODEC2_MODE_3200 0
#define CODEC2_MODE_2400 1
#define CODEC2_MODE_1600 2
#define CODEC2_MODE_1400 3
#define CODEC2_MODE_1300 4
#define CODEC2_MODE_1200 5
#define CODEC2_MODE_700C 8

#ifndef CODEC2_MODE_EN_DEFAULT
#define CODEC2_MODE_EN_DEFAULT 1
#endif

// by default we enable all modes
// disable during compile time with -DCODEC2_MODE_1600_EN=0
// all but CODEC2 1600 are enabled then

// or the other way round
//  -DCODEC2_MODE_EN_DEFAULT=0 -DCODEC2_MODE_1600_EN=1
//  only CODEC2 Mode 1600

#if !defined(CODEC2_MODE_3200_EN)
#define CODEC2_MODE_3200_EN CODEC2_MODE_EN_DEFAULT
#endif
#if !defined(CODEC2_MODE_2400_EN)
#define CODEC2_MODE_2400_EN CODEC2_MODE_EN_DEFAULT
#endif
#if !defined(CODEC2_MODE_1600_EN)
#define CODEC2_MODE_1600_EN CODEC2_MODE_EN_DEFAULT
#endif
#if !defined(CODEC2_MODE_1400_EN)
#define CODEC2_MODE_1400_EN CODEC2_MODE_EN_DEFAULT
#endif
#if !defined(CODEC2_MODE_1300_EN)
#define CODEC2_MODE_1300_EN CODEC2_MODE_EN_DEFAULT
#endif
#if !defined(CODEC2_MODE_1200_EN)
#define CODEC2_MODE_1200_EN CODEC2_MODE_EN_DEFAULT
#endif
#if !defined(CODEC2_MODE_700C_EN)
#define CODEC2_MODE_700C_EN CODEC2_MODE_EN_DEFAULT
#endif

#define CODEC2_MODE_ACTIVE(mode_name, var) \
  ((mode_name##_EN) == 0 ? 0 : (var) == mode_name)

struct CODEC2;

struct CODEC2 *codec2_create(int mode);
void codec2_destroy(struct CODEC2 *codec2_state);
void codec2_encode(struct CODEC2 *codec2_state, unsigned char bytes[],
                   short speech_in[]);
void codec2_decode(struct CODEC2 *codec2_state, short speech_out[],
                   const unsigned char bytes[]);
void codec2_decode_ber(struct CODEC2 *codec2_state, short speech_out[],
                       const unsigned char *bytes, float ber_est);
int codec2_samples_per_frame(struct CODEC2 *codec2_state);
int codec2_bits_per_frame(struct CODEC2 *codec2_state);
int codec2_bytes_per_frame(struct CODEC2 *codec2_state);

void codec2_set_lpc_post_filter(struct CODEC2 *codec2_state, int enable,
                                int bass_boost, float beta, float gamma);
int codec2_get_spare_bit_index(struct CODEC2 *codec2_state);
int codec2_rebuild_spare_bit(struct CODEC2 *codec2_state, char unpacked_bits[]);
void codec2_set_natural_or_gray(struct CODEC2 *codec2_state, int gray);
void codec2_set_softdec(struct CODEC2 *c2, float *softdec);
float codec2_get_energy(struct CODEC2 *codec2_state, const unsigned char *bits);

// support for ML and VQ experiments
void codec2_open_mlfeat(struct CODEC2 *codec2_state, char *feat_filename,
                        char *model_filename);
void codec2_load_codebook(struct CODEC2 *codec2_state, int num, char *filename);
float codec2_get_var(struct CODEC2 *codec2_state);
float *codec2_enable_user_ratek(struct CODEC2 *codec2_state, int *K);

// 700C post filter and equaliser
void codec2_700c_post_filter(struct CODEC2 *codec2_state, bool en);
void codec2_700c_eq(struct CODEC2 *codec2_state, bool en);

/* Pitch-preserving streaming time-scale modification of the 700C bit stream.
 *
 * The stretcher consumes 4-byte 700C packets and produces 80 sample (10 ms)
 * PCM sub-frames directly from the 700C parameter surface, never via a PCM
 * resampler.  Source position x is measured in Q16 units of 10 ms and starts
 * at 0.  Packet j supplies the right end point of the source interval
 * [4j, 4j+4); its left end point is packet j-1, or for j = 0 the 700C
 * initialisation state (0 dB spectrum, unvoiced).  After every real 80 point
 * sub-frame x advances by the current step (default 65536 = 1x; the legal
 * range 32768..131072 covers 0.5x..2x).  Changing the step takes effect on
 * the next successful render and never alters already generated sound.
 *
 * push() takes ownership of a copy of the packet.  It returns 0 on success,
 * 1 when four packets are already queued ahead of the play head, and -1 for
 * invalid arguments.  render() returns 80 after writing 80 samples, 0 when
 * the right end point for the current x is not available yet (the caller
 * should supply more packets), -2 once the finished stream has been fully
 * played, and -1 for invalid arguments (including capacity < 80).  A render
 * call that does not return 80 leaves *pcm untouched.
 *
 * finish() declares that the N packets received so far are the complete
 * input; after x >= 4*N*65536 render keeps returning -2.  It may be called
 * more than once, and on an empty stream it simply ends it.  No further
 * push() is accepted after finish().
 */
struct CODEC2_700C_STRETCH;

struct CODEC2_700C_STRETCH *codec2_700c_stretch_create(uint32_t seed);
void codec2_700c_stretch_destroy(struct CODEC2_700C_STRETCH *stretch);
int codec2_700c_stretch_push(struct CODEC2_700C_STRETCH *stretch,
                             const unsigned char *packet, size_t bytes);
int codec2_700c_stretch_set_step(struct CODEC2_700C_STRETCH *stretch,
                                 uint32_t step);
int codec2_700c_stretch_render(struct CODEC2_700C_STRETCH *stretch, short *pcm,
                               size_t capacity);
int codec2_700c_stretch_finish(struct CODEC2_700C_STRETCH *stretch);

#ifdef TASK_OBSERVE
/* Read-only observation hook used by the task regression tests: records the
 * model that actually entered the synthesiser on the last render. */
struct codec2_700c_stretch_observe {
  int have_model;
  uint64_t x;
  int64_t interval;
  float u;
  float Wo;
  int voiced;
  int L;
  float rate_K[20];
  uint32_t rng;
  unsigned rand_calls;
};
int codec2_700c_stretch_observe_get(struct CODEC2_700C_STRETCH *stretch,
                                    struct codec2_700c_stretch_observe *out);
#endif

#ifdef __cplusplus
}
#endif

#endif
