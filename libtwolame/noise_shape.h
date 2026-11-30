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
 * Causal subband noise shaping.
 *
 * For every transmitted subband sample the quantizer target is
 * t = x - beta * e where e is the physical amplitude error left by the
 * previous sample of the same channel/subband.  The Layer II code word q
 * is chosen (with the transmitted scale S and L-level quantizer) to
 * minimise (r - t)^2, where r = S * (2*q + 1 - L) / L is the value the
 * decoder will reconstruct, and the new error is stored as e = r - t.
 *
 * This header only depends on the public twolame.h so that external
 * diagnostics/tests can include it without pulling in config.h.
 */

#ifndef TWOLAME_NOISE_SHAPE_H
#define TWOLAME_NOISE_SHAPE_H

#include "twolame.h"

#define TWOLAME_NS_SBLIMIT      32
#define TWOLAME_NS_GROUPS       3
#define TWOLAME_NS_SCALE_BLOCK  12

typedef struct twolame_ns_state twolame_ns_state;

/* One read-only observation of a transmitted subband sample. */
typedef struct {
    int ch;                     /* channel the error history belongs to */
    int gr;                     /* SCFSI group (0..2) */
    int j;                      /* sample inside the group (0..11) */
    int sb;                     /* subband */
    int levels;                 /* L of the quantizer used */
    int joint;                  /* nonzero in the joint stereo region */
    double scale;               /* transmitted reconstruction scale S */
    double x;                   /* physical subband sample before quantization */
    double target;              /* t = x - beta * previous physical error */
    double recon;               /* r = S * (2*q + 1 - L) / L */
    double error;               /* e = r - t (physical amplitude units) */
    unsigned int code;          /* transmitted Layer II code word q */
} twolame_ns_record;

typedef struct {
    unsigned int count;
    twolame_ns_record record[2 * TWOLAME_NS_GROUPS *
                             TWOLAME_NS_SCALE_BLOCK * TWOLAME_NS_SBLIMIT];
} twolame_ns_log;

/* Allocate/destroy the per-instance feedback history. */
twolame_ns_state *twolame_ns_state_create(void);
void twolame_ns_state_destroy(twolame_ns_state *state);

/* Copy the observation log recorded by the most recent twolame_ns_apply(). */
void twolame_ns_state_get_log(const twolame_ns_state *state, twolame_ns_log *out);

/*
 * Core quantization pass over explicit arrays, in real subband sample
 * order (group, sample, subband, channel).  levels[ch][sb] gives the L
 * of the allocation selected for this frame; a zero entry means the
 * subband is not transmitted and both channel histories for it are
 * cleared.  scale/x use physical amplitude units.  For joint subbands
 * (nch == 2 && sb >= jsbound) a single code is selected against the sum
 * of both channels' squared errors while each channel keeps its own
 * history.  Code words are written into out exactly as Layer II expects.
 */
void twolame_ns_apply(twolame_ns_state *state, int nch, int sblimit, int jsbound,
                      double beta, const int levels[2][TWOLAME_NS_SBLIMIT],
                      const double scale[2][TWOLAME_NS_GROUPS][TWOLAME_NS_SBLIMIT],
                      const double x[2][TWOLAME_NS_GROUPS][TWOLAME_NS_SCALE_BLOCK]
                      [TWOLAME_NS_SBLIMIT],
                      unsigned int out[2][TWOLAME_NS_GROUPS][TWOLAME_NS_SCALE_BLOCK]
                      [TWOLAME_NS_SBLIMIT]);

/* Frame-level entry point called from encode_frame().  In the joint
   stereo region the shared code is scored against each channel's own
   physical sample and its own transmitted scale factor. */
void twolame_ns_quantize_frame(twolame_options *opts,
                               unsigned int sf_index[2][3][TWOLAME_NS_SBLIMIT],
                               double sb_samples[2][3][TWOLAME_NS_SCALE_BLOCK]
                               [TWOLAME_NS_SBLIMIT],
                               unsigned int bit_alloc[2][TWOLAME_NS_SBLIMIT],
                               unsigned int sbband[2][3][TWOLAME_NS_SCALE_BLOCK]
                               [TWOLAME_NS_SBLIMIT]);

/* Copy the observation log of the most recently quantized frame. */
void twolame_ns_get_log(const twolame_options *opts, twolame_ns_log *out);

#endif                          /* TWOLAME_NOISE_SHAPE_H */

// vim:ts=4:sw=4:nowrap:
