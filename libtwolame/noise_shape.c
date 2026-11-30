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
 * Causal noise shaping on the real Layer II subband quantizer.
 * See noise_shape.h for the recurrence and its ordering rules.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "twolame.h"
#include "common.h"
#include "mem.h"
#include "noise_shape.h"

/* Duplicated from encode.c: these describe the Layer II allocation
   tables and must stay in lock-step with the writer there. */
static const int ns_step_index[9][16] = {
    /* 0 */ {0, 1, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17},
    /* 1 */ {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17},
    /* 2 */ {0, 1, 2, 3, 4, 5, 6, 17, 0, 0, 0, 0, 0, 0, 0, 0},
    /* 3 */ {0, 1, 2, 17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    /* 4 */ {0, 1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16},
    /* 5 */ {0, 1, 2, 4, 5, 6, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0},
    /* 6 */ {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    /* 7 */ {0, 1, 2, 4, 5, 6, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0},
    /* 8 */ {0, 1, 2, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}
};

static const int ns_line[5][SBLIMIT] = {
    {0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, -1, -1, -1,
     -1, -1},
    {0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, -1,
     -1},
    {4, 4, 5, 5, 5, 5, 5, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
     -1, -1, -1, -1, -1, -1},
    {4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
     -1, -1, -1, -1, -1},
    {6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8}
};

/* Number of reconstruction levels L for each step index. */
static const int ns_steps[18] =
{ 0, 3, 5, 7, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383, 32767, 65535 };

/* ISO11172 Table B.1 scale factors; index 63 is the practical floor. */
static const FLOAT ns_scalefactor[64] = {
    2.00000000000000, 1.58740105196820, 1.25992104989487,
    1.00000000000000, 0.79370052598410, 0.62996052494744, 0.50000000000000,
    0.39685026299205, 0.31498026247372, 0.25000000000000, 0.19842513149602,
    0.15749013123686, 0.12500000000000, 0.09921256574801, 0.07874506561843,
    0.06250000000000, 0.04960628287401, 0.03937253280921, 0.03125000000000,
    0.02480314143700, 0.01968626640461, 0.01562500000000, 0.01240157071850,
    0.00984313320230, 0.00781250000000, 0.00620078535925, 0.00492156660115,
    0.00390625000000, 0.00310039267963, 0.00246078330058, 0.00195312500000,
    0.00155019633981, 0.00123039165029, 0.00097656250000, 0.00077509816991,
    0.00061519582514, 0.000488281250000, 0.00038754908495, 0.00030759791257,
    0.00024414062500, 0.00019377454248, 0.00015379895629, 0.00012207031250,
    0.00009688727124, 0.00007689947814, 0.00006103515625, 0.00004844363562,
    0.00003844973907, 0.00003051757813, 0.00002422181781, 0.00001922486954,
    0.00001525878906, 0.00001211090890, 0.00000961243477, 0.00000762939453,
    0.00000605545445, 0.00000480621738, 0.00000381469727, 0.00000302772723,
    0.00000240310869, 0.00000190734863, 0.00000151386361, 0.00000120155435,
    1E-20
};

struct twolame_ns_state {
    /* Physical amplitude error of the previous transmitted sample for
       each channel and subband.  Never a normalized value. */
    FLOAT error[2][TWOLAME_NS_SBLIMIT];
    twolame_ns_log log;
};

twolame_ns_state *twolame_ns_state_create(void)
{
    twolame_ns_state *state = (twolame_ns_state *) TWOLAME_MALLOC(sizeof(twolame_ns_state));
    if (state == NULL)
        return NULL;
    memset(state, 0, sizeof(*state));
    return state;
}

void twolame_ns_state_destroy(twolame_ns_state *state)
{
    TWOLAME_FREE(state);
}

void twolame_ns_state_get_log(const twolame_ns_state *state, twolame_ns_log *out)
{
    if (out == NULL)
        return;
    if (state == NULL) {
        out->count = 0;
        return;
    }
    *out = state->log;
}

static double ns_recon(double scale, unsigned int code, int levels)
{
    return scale * (double) (2 * (int) code + 1 - levels) / (double) levels;
}

/* Reconstruction points are uniformly spaced: r(q) = A*q + C with
   A = 2S/L and C = S*(1-L)/L, making the squared error convex in q.
   The continuous optimum only locates the candidate range (its clamped
   floor and the two neighbours); the final decision evaluates the
   direct reconstruction r(q) = S*(2q+1-L)/L, exactly as an exhaustive
   scan would, so ties keep the smaller code word identically. */
static int ns_optimum_index(double qstar, int levels)
{
    int q0 = (int) floor(qstar + 0.5);

    if (q0 < 0)
        q0 = 0;
    if (q0 > levels - 1)
        q0 = levels - 1;
    return q0;
}

/* Single channel: minimise (r(q) - target)^2. */
static unsigned int ns_choose_code(double target, double scale, int levels)
{
    double a = 2.0 * scale / (double) levels;
    double c = scale * (double) (1 - levels) / (double) levels;
    double qstar = -(c - target) / a;   /* continuous optimum */
    int q0 = ns_optimum_index(qstar, levels);
    int q;
    unsigned int best = 0;
    double best_cost = 0.0;
    int have = 0;

    for (q = q0 - 1; q <= q0 + 1; q++) {
        if (q < 0 || q >= levels)
            continue;
        double diff = ns_recon(scale, (unsigned int) q, levels) - target;
        double cost = diff * diff;
        if (!have || cost < best_cost) {
            best_cost = cost;
            best = (unsigned int) q;
            have = 1;
        }
    }
    return best;
}

/* Joint band: one shared q minimising the sum of both channels' squared
   errors, each with its own transmitted scale. */
static unsigned int ns_choose_joint(double t0, double s0, double t1, double s1, int levels)
{
    double a0 = 2.0 * s0 / (double) levels;
    double c0 = s0 * (double) (1 - levels) / (double) levels;
    double a1 = 2.0 * s1 / (double) levels;
    double c1 = s1 * (double) (1 - levels) / (double) levels;
    double denom = a0 * a0 + a1 * a1;
    double qstar = -(a0 * (c0 - t0) + a1 * (c1 - t1)) / denom;
    int q0 = ns_optimum_index(qstar, levels);
    int q;
    unsigned int best = 0;
    double best_cost = 0.0;
    int have = 0;

    for (q = q0 - 1; q <= q0 + 1; q++) {
        if (q < 0 || q >= levels)
            continue;
        double e0 = ns_recon(s0, (unsigned int) q, levels) - t0;
        double e1 = ns_recon(s1, (unsigned int) q, levels) - t1;
        double cost = e0 * e0 + e1 * e1;
        if (!have || cost < best_cost) {
            best_cost = cost;
            best = (unsigned int) q;
            have = 1;
        }
    }
    return best;
}

static void ns_log_record(twolame_ns_state *state, int ch, int gr, int j, int sb,
                          int levels, int joint, double scale, double x, double target,
                          double recon, double error, unsigned int code)
{
    twolame_ns_record *rec;

    if (state->log.count >= sizeof(state->log.record) / sizeof(state->log.record[0]))
        return;
    rec = &state->log.record[state->log.count++];
    rec->ch = ch;
    rec->gr = gr;
    rec->j = j;
    rec->sb = sb;
    rec->levels = levels;
    rec->joint = joint;
    rec->scale = scale;
    rec->x = x;
    rec->target = target;
    rec->recon = recon;
    rec->error = error;
    rec->code = code;
}

void twolame_ns_apply(twolame_ns_state *state, int nch, int sblimit, int jsbound,
                      double beta, const int levels[2][TWOLAME_NS_SBLIMIT],
                      const double scale[2][TWOLAME_NS_GROUPS][TWOLAME_NS_SBLIMIT],
                      const double x[2][TWOLAME_NS_GROUPS][TWOLAME_NS_SCALE_BLOCK]
                      [TWOLAME_NS_SBLIMIT],
                      unsigned int out[2][TWOLAME_NS_GROUPS][TWOLAME_NS_SCALE_BLOCK]
                      [TWOLAME_NS_SBLIMIT])
{
    int gr, j, sb, ch;

    if (state == NULL)
        return;
    state->log.count = 0;
    memset(out, 0,
           sizeof(unsigned int) * 2 * TWOLAME_NS_GROUPS * TWOLAME_NS_SCALE_BLOCK *
           TWOLAME_NS_SBLIMIT);

    /* Subbands that are truncated or that get no allocation this frame
       carry no samples: both histories for that subband are cleared so
       that no feedback leaks across allocation or joint-boundary moves. */
    for (sb = 0; sb < TWOLAME_NS_SBLIMIT; sb++) {
        if (sb >= sblimit) {
            state->error[0][sb] = 0.0;
            state->error[1][sb] = 0.0;
            continue;
        }
        if (nch == 2 && sb >= jsbound) {
            if (levels[0][sb] == 0) {
                state->error[0][sb] = 0.0;
                state->error[1][sb] = 0.0;
            }
        } else {
            for (ch = 0; ch < nch; ch++)
                if (levels[ch][sb] == 0)
                    state->error[ch][sb] = 0.0;
        }
    }

    /* Real Layer II sample order: group, sample-in-group, subband,
       channel (one channel in the joint region). */
    for (gr = 0; gr < TWOLAME_NS_GROUPS; gr++)
        for (j = 0; j < TWOLAME_NS_SCALE_BLOCK; j++)
            for (sb = 0; sb < sblimit; sb++) {
                int channels = (nch == 2 && sb >= jsbound) ? 1 : nch;
                int joint = (channels == 1 && nch == 2);

                if (joint) {
                    int L = levels[0][sb];
                    unsigned int code;
                    double S0, S1, t0, t1, r0, r1, e0, e1;

                    if (L == 0)
                        continue;

                    S0 = scale[0][gr][sb];
                    S1 = scale[1][gr][sb];
                    t0 = x[0][gr][j][sb] - beta * state->error[0][sb];
                    t1 = x[1][gr][j][sb] - beta * state->error[1][sb];

                    /* One shared code word, chosen against the sum of
                       the two channels' squared errors, each evaluated
                       with its own transmitted scale. */
                    code = ns_choose_joint(t0, S0, t1, S1, L);
                    r0 = ns_recon(S0, code, L);
                    r1 = ns_recon(S1, code, L);
                    e0 = r0 - t0;
                    e1 = r1 - t1;

                    out[0][gr][j][sb] = code;
                    out[1][gr][j][sb] = code;
                    state->error[0][sb] = e0;
                    state->error[1][sb] = e1;

                    ns_log_record(state, 0, gr, j, sb, L, 1, S0, x[0][gr][j][sb], t0, r0, e0,
                                  code);
                    ns_log_record(state, 1, gr, j, sb, L, 1, S1, x[1][gr][j][sb], t1, r1, e1,
                                  code);
                } else {
                    for (ch = 0; ch < channels; ch++) {
                        int L = levels[ch][sb];
                        double S, target, recon, error;
                        unsigned int code;

                        if (L == 0)
                            continue;

                        S = scale[ch][gr][sb];
                        target = x[ch][gr][j][sb] - beta * state->error[ch][sb];
                        code = ns_choose_code(target, S, L);
                        recon = ns_recon(S, code, L);
                        error = recon - target;

                        out[ch][gr][j][sb] = code;
                        state->error[ch][sb] = error;

                        ns_log_record(state, ch, gr, j, sb, L, 0, S, x[ch][gr][j][sb], target,
                                      recon, error, code);
                    }
                }
            }
}

void twolame_ns_quantize_frame(twolame_options *opts,
                               unsigned int sf_index[2][3][TWOLAME_NS_SBLIMIT],
                               double sb_samples[2][3][TWOLAME_NS_SCALE_BLOCK]
                               [TWOLAME_NS_SBLIMIT],
                               unsigned int bit_alloc[2][TWOLAME_NS_SBLIMIT],
                               unsigned int sbband[2][3][TWOLAME_NS_SCALE_BLOCK]
                               [TWOLAME_NS_SBLIMIT])
{
    int levels[2][TWOLAME_NS_SBLIMIT];
    double scale[2][TWOLAME_NS_GROUPS][TWOLAME_NS_SBLIMIT];
    double x[2][TWOLAME_NS_GROUPS][TWOLAME_NS_SCALE_BLOCK][TWOLAME_NS_SBLIMIT];
    int nch = opts->num_channels_out;
    int sblimit = opts->sblimit;
    int jsbound = opts->jsbound;
    int sb, gr, j, ch;

    memset(levels, 0, sizeof(levels));
    memset(scale, 0, sizeof(scale));
    memset(x, 0, sizeof(x));

    for (sb = 0; sb < sblimit; sb++) {
        int joint = (nch == 2 && sb >= jsbound);
        int channels = joint ? 1 : nch;

        for (ch = 0; ch < channels; ch++) {
            int thisline = ns_line[opts->tablenum][sb];
            int qci = ns_step_index[thisline][bit_alloc[ch][sb]];
            levels[ch][sb] = ns_steps[qci];
        }
        if (joint)
            levels[1][sb] = levels[0][sb];
    }

    /* Every channel is reconstructed from its own transmitted scale
       factor and compared against its own physical sample, including the
       joint region where only one code word is sent. */
    for (ch = 0; ch < nch; ch++)
        for (gr = 0; gr < TWOLAME_NS_GROUPS; gr++)
            for (sb = 0; sb < sblimit; sb++)
                scale[ch][gr][sb] = (double) ns_scalefactor[sf_index[ch][gr][sb]];

    for (ch = 0; ch < nch; ch++)
        for (gr = 0; gr < TWOLAME_NS_GROUPS; gr++)
            for (j = 0; j < TWOLAME_NS_SCALE_BLOCK; j++)
                for (sb = 0; sb < sblimit; sb++)
                    x[ch][gr][j][sb] = (double) sb_samples[ch][gr][j][sb];

    twolame_ns_apply(opts->ns_state, nch, sblimit, jsbound, (double) opts->noise_shaping_beta,
                     levels, scale, x, sbband);
}

void twolame_ns_get_log(const twolame_options *opts, twolame_ns_log *out)
{
    if (opts == NULL || out == NULL || opts->ns_state == NULL) {
        if (out != NULL)
            out->count = 0;
        return;
    }
    *out = opts->ns_state->log;
}

int twolame_set_noise_shaping(twolame_options *glopts, double beta)
{
    if (glopts == NULL)
        return -1;
    /* The configuration is frozen once the encoder is initialised. */
    if (glopts->twolame_init)
        return -1;
    if (!isfinite(beta) || beta < 0.0 || beta > 0.95)
        return -1;
    glopts->noise_shaping_beta = beta;
    return 0;
}

double twolame_get_noise_shaping(const twolame_options *glopts)
{
    if (glopts == NULL)
        return -1.0;
    return glopts->noise_shaping_beta;
}

// vim:ts=4:sw=4:nowrap:
