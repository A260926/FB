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
 * Noise shaping task cases.
 *
 *  recurrence - hand-computable feedback recurrence on the core routine
 *               (scale switches, saturation, grouped levels, zero
 *               allocation recovery, truncation, API rules)
 *  joint      - single shared code word with per-channel scales,
 *               histories and stereo/joint boundary migration
 *  stream     - full public PCM entry points with an independent Layer II
 *               bitstream parser cross-checked against the read-only
 *               observation log, plus determinism and flush rules
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "twolame.h"
#include "noise_shape.h"
#include "task_support/check.h"

#define NSB 32
#define NGR 3
#define NBLK 12
#define EPS 1e-9

/* Independent copies of the Layer II allocation/syntax tables.  These
   are deliberately written separately from the library code. */
static const int t_line[5][NSB] = {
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
static const int t_nbal[9] = { 4, 4, 3, 2, 4, 3, 4, 3, 2 };
static const int t_step_index[9][16] = {
    {0, 1, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17},
    {0, 1, 2, 3, 4, 5, 6, 17, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 1, 2, 17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16},
    {0, 1, 2, 4, 5, 6, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {0, 1, 2, 4, 5, 6, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 1, 2, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}
};
static const int t_steps[18] =
{ 0, 3, 5, 7, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383, 32767, 65535 };
static const int t_bits[18] = { 0, 5, 7, 3, 10, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
static const int t_group[18] = { 0, 1, 1, 3, 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3 };
static const int t_sblimit[5] = { 27, 30, 8, 12, 30 };
static const double t_scalefactor[64] = {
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

static int approx(double a, double b)
{
    return fabs(a - b) <= EPS * (1.0 + fabs(a) + fabs(b));
}

static double recon_value(double scale, unsigned int code, int levels)
{
    return scale * (double) (2 * (int) code + 1 - levels) / (double) levels;
}

/* Independent argmin with strict comparison so an exact tie keeps the
   smaller code word. */
static unsigned int best_code(double target, double scale, int levels)
{
    int q;
    unsigned int best = 0;
    double best_cost = 0.0;
    for (q = 0; q < levels; q++) {
        double d = recon_value(scale, (unsigned int) q, levels) - target;
        double cost = d * d;
        if (q == 0 || cost < best_cost) {
            best_cost = cost;
            best = (unsigned int) q;
        }
    }
    return best;
}

/*
 * Fully independent oracle for twolame_ns_apply().  It walks the same
 * real sample order and keeps the physical-amplitude error history in
 * err[], clearing a channel/subband history when nothing is transmitted.
 */
static void sim_apply(int nch, int sblimit, int jsbound, double beta,
                      const int levels[2][NSB],
                      const double scale[2][NGR][NSB],
                      const double x[2][NGR][NBLK][NSB],
                      unsigned int exp[2][NGR][NBLK][NSB], double err[2][NSB])
{
    int gr, j, sb, ch;

    for (sb = 0; sb < NSB; sb++) {
        if (sb >= sblimit) {
            err[0][sb] = err[1][sb] = 0.0;
            continue;
        }
        if (nch == 2 && sb >= jsbound) {
            if (levels[0][sb] == 0)
                err[0][sb] = err[1][sb] = 0.0;
        } else {
            for (ch = 0; ch < nch; ch++)
                if (levels[ch][sb] == 0)
                    err[ch][sb] = 0.0;
        }
    }

    for (gr = 0; gr < NGR; gr++)
        for (j = 0; j < NBLK; j++)
            for (sb = 0; sb < sblimit; sb++) {
                int joint = (nch == 2 && sb >= jsbound);
                if (joint) {
                    int L = levels[0][sb];
                    if (L == 0)
                        continue;
                    double t0 = x[0][gr][j][sb] - beta * err[0][sb];
                    double t1 = x[1][gr][j][sb] - beta * err[1][sb];
                    unsigned int best = 0;
                    double best_cost = 0.0;
                    for (int q = 0; q < L; q++) {
                        double d0 = recon_value(scale[0][gr][sb], q, L) - t0;
                        double d1 = recon_value(scale[1][gr][sb], q, L) - t1;
                        double cost = d0 * d0 + d1 * d1;
                        if (q == 0 || cost < best_cost) {
                            best_cost = cost;
                            best = (unsigned int) q;
                        }
                    }
                    exp[0][gr][j][sb] = exp[1][gr][j][sb] = best;
                    err[0][sb] = recon_value(scale[0][gr][sb], best, L) - t0;
                    err[1][sb] = recon_value(scale[1][gr][sb], best, L) - t1;
                } else {
                    for (ch = 0; ch < nch; ch++) {
                        int L = levels[ch][sb];
                        if (L == 0)
                            continue;
                        double target = x[ch][gr][j][sb] - beta * err[ch][sb];
                        unsigned int code = best_code(target, scale[ch][gr][sb], L);
                        exp[ch][gr][j][sb] = code;
                        err[ch][sb] = recon_value(scale[ch][gr][sb], code, L) - target;
                    }
                }
            }
}

static void zero_frames(int levels[2][NSB], double scale[2][NGR][NSB],
                        double x[2][NGR][NBLK][NSB], unsigned int out[2][NGR][NBLK][NSB])
{
    memset(levels, 0, sizeof(int) * 2 * NSB);
    memset(scale, 0, sizeof(double) * 2 * NGR * NSB);
    memset(x, 0, sizeof(double) * 2 * NGR * NBLK * NSB);
    memset(out, 0, sizeof(unsigned int) * 2 * NGR * NBLK * NSB);
}

/************************ recurrence group ************************/

static int api_rules(void)
{
    twolame_options *o = twolame_init();
    TASK_CHECK(o != NULL);
    TASK_CHECK(twolame_get_noise_shaping(o) == 0.0);
    TASK_CHECK(twolame_get_noise_shaping(NULL) < 0.0);

    TASK_CHECK(twolame_set_noise_shaping(o, 0.95) == 0);
    TASK_CHECK(twolame_get_noise_shaping(o) == 0.95);
    TASK_CHECK(twolame_set_noise_shaping(o, 0.0) == 0);
    TASK_CHECK(twolame_get_noise_shaping(o) == 0.0);
    TASK_CHECK(twolame_set_noise_shaping(o, 0.75) == 0);

    /* Illegal values are rejected and leave the previous value intact. */
    TASK_CHECK(twolame_set_noise_shaping(o, -0.01) < 0);
    TASK_CHECK(twolame_get_noise_shaping(o) == 0.75);
    TASK_CHECK(twolame_set_noise_shaping(o, 0.9500001) < 0);
    TASK_CHECK(twolame_get_noise_shaping(o) == 0.75);
    TASK_CHECK(twolame_set_noise_shaping(o, NAN) < 0);
    TASK_CHECK(twolame_set_noise_shaping(o, INFINITY) < 0);
    TASK_CHECK(twolame_set_noise_shaping(NULL, 0.5) < 0);
    TASK_CHECK(twolame_get_noise_shaping(o) == 0.75);

    twolame_set_num_channels(o, 1);
    twolame_set_mode(o, TWOLAME_MONO);
    twolame_set_in_samplerate(o, 44100);
    twolame_set_out_samplerate(o, 44100);
    twolame_set_bitrate(o, 64);
    twolame_set_verbosity(o, 0);
    TASK_CHECK(twolame_init_params(o) == 0);

    /* Configuration is frozen after a successful init. */
    TASK_CHECK(twolame_set_noise_shaping(o, 0.5) < 0);
    TASK_CHECK(twolame_get_noise_shaping(o) == 0.75);
    twolame_close(&o);

    /* Unsupported combinations are rejected at init time. */
    o = twolame_init();
    TASK_CHECK(o != NULL);
    TASK_CHECK(twolame_set_noise_shaping(o, 0.5) == 0);
    twolame_set_num_channels(o, 2);
    twolame_set_mode(o, TWOLAME_DUAL_CHANNEL);
    twolame_set_in_samplerate(o, 44100);
    twolame_set_out_samplerate(o, 44100);
    twolame_set_bitrate(o, 192);
    twolame_set_verbosity(o, 0);
    TASK_CHECK(twolame_init_params(o) < 0);
    twolame_close(&o);

    o = twolame_init();
    TASK_CHECK(o != NULL);
    TASK_CHECK(twolame_set_noise_shaping(o, 0.5) == 0);
    TASK_CHECK(twolame_set_VBR(o, 1) == 0);
    twolame_set_num_channels(o, 2);
    twolame_set_mode(o, TWOLAME_STEREO);
    twolame_set_in_samplerate(o, 44100);
    twolame_set_out_samplerate(o, 44100);
    twolame_set_bitrate(o, 192);
    twolame_set_verbosity(o, 0);
    TASK_CHECK(twolame_init_params(o) < 0);
    twolame_close(&o);
    return 0;
}

static int recurrence_basic(void)
{
    static int levels[2][NSB];
    static double scale[2][NGR][NSB];
    static double x[2][NGR][NBLK][NSB];
    static unsigned int out[2][NGR][NBLK][NSB];
    static unsigned int exp[2][NGR][NBLK][NSB];
    static double err[2][NSB];
    twolame_ns_state *st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);

    zero_frames(levels, scale, x, out);
    levels[0][0] = 3;           /* L = 3 grouped quantizer */
    for (int g = 0; g < NGR; g++)
        scale[0][g][0] = 1.0;
    /* Adjacent hand-computed samples at the very start of the band. */
    x[0][0][0][0] = 0.5;
    x[0][0][1][0] = 0.5;
    x[0][0][2][0] = -0.5;
    for (int j = 3; j < NBLK; j++)
        x[0][0][j][0] = 0.3 * sin(0.7 * j);

    twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
    memset(err, 0, sizeof(err));
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 1, 1, 0.5, levels, scale, x, exp, err);

    /* Hand calculation for the first three samples (beta = 1/2, L=3,
       S = 1, initial history zero):
       t0 = 1/2  -> q = 2, r = 2/3, e0 = 1/6
       t1 = 5/12 -> q = 2, r = 2/3, e1 = 1/4
       t2 = -5/8 -> q = 0, r = -2/3, e2 = -1/24 */
    TASK_CHECK(out[0][0][0][0] == 2);
    TASK_CHECK(out[0][0][1][0] == 2);
    TASK_CHECK(out[0][0][2][0] == 0);
    /* Every remaining code follows the same independently simulated
       recurrence over the full 36 samples of the frame. */
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++)
            TASK_CHECK(out[0][g][j][0] == exp[0][g][j][0]);

    /* A second frame continues from the stored physical error: the
       oracle seeds its history with the previous final value. */
    memset(x, 0, sizeof(x));
    for (int j = 0; j < NBLK; j++)
        x[0][0][j][0] = 0.4 * cos(0.5 * j);
    twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 1, 1, 0.5, levels, scale, x, exp, err);
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++)
            TASK_CHECK(out[0][g][j][0] == exp[0][g][j][0]);

    /* Exact ties keep the smaller code word (zero initial history). */
    twolame_ns_state_destroy(st);
    st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);
    memset(x, 0, sizeof(x));
    x[0][0][0][0] = 1.0 / 3.0;  /* midway between r = 0 and r = 2/3 */
    twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
    TASK_CHECK(out[0][0][0][0] == 1);
    memset(x, 0, sizeof(x));
    twolame_ns_state_destroy(st);
    st = twolame_ns_state_create();
    x[0][0][0][0] = -1.0 / 3.0; /* midway between r = -2/3 and r = 0 */
    twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
    TASK_CHECK(out[0][0][0][0] == 0);

    twolame_ns_state_destroy(st);
    return 0;
}

static int recurrence_saturation(void)
{
    static int levels[2][NSB];
    static double scale[2][NGR][NSB];
    static double x[2][NGR][NBLK][NSB];
    static unsigned int out[2][NGR][NBLK][NSB];
    static unsigned int exp[2][NGR][NBLK][NSB];
    static double err[2][NSB];
    twolame_ns_state *st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);

    zero_frames(levels, scale, x, out);
    levels[0][0] = 3;
    for (int g = 0; g < NGR; g++)
        scale[0][g][0] = 0.0625;     /* small transmitted scale */
    x[0][0][0][0] = 5.0;             /* far above reconstruction range */
    x[0][0][1][0] = 5.0;
    x[0][0][2][0] = -5.0;            /* far below */
    for (int j = 3; j < NBLK; j++)
        x[0][0][j][0] = 0.05 * sin(j);

    twolame_ns_apply(st, 1, 1, 1, 0.75, levels, scale, x, out);
    memset(err, 0, sizeof(err));
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 1, 1, 0.75, levels, scale, x, exp, err);
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++)
            TASK_CHECK(out[0][g][j][0] == exp[0][g][j][0]);

    double rtop = recon_value(0.0625, 2, 3);
    double rbot = recon_value(0.0625, 0, 3);
    TASK_CHECK(rtop > 0.0 && rbot < 0.0);
    TASK_CHECK(out[0][0][0][0] == 2);   /* saturated high endpoint */

    /* From a clean history, a far-out-of-range negative sample saturates
       to the low endpoint q = 0. */
    twolame_ns_state_destroy(st);
    st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);
    memset(x, 0, sizeof(x));
    x[0][0][0][0] = -5.0;
    twolame_ns_apply(st, 1, 1, 1, 0.75, levels, scale, x, out);
    TASK_CHECK(out[0][0][0][0] == 0);   /* saturated low endpoint */

    /* Endpoint saturation feeds back the physical reconstruction
       error of the endpoint value, not a clipped target. */
    double e0 = rtop - 5.0;
    double t1 = 5.0 - 0.75 * e0;
    twolame_ns_state_destroy(st);
    st = twolame_ns_state_create();
    memset(err, 0, sizeof(err));     /* mirror the freshly created state */
    memset(x, 0, sizeof(x));
    x[0][0][0][0] = 5.0;
    x[0][0][1][0] = 5.0;
    twolame_ns_apply(st, 1, 1, 1, 0.75, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 1, 1, 0.75, levels, scale, x, exp, err);
    TASK_CHECK(out[0][0][0][0] == 2);
    TASK_CHECK(out[0][0][1][0] == best_code(t1, 0.0625, 3));
    TASK_CHECK(fabs(e0) > 1.0);         /* physical amplitude units */

    /* A fresh frame inherits the prior physical error: with a zero
       physical sample the target is -beta*e rather than zero. */
    double prev_err = err[0][0];
    memset(x, 0, sizeof(x));
    twolame_ns_apply(st, 1, 1, 1, 0.75, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 1, 1, 0.75, levels, scale, x, exp, err);
    TASK_CHECK(out[0][0][0][0] == exp[0][0][0][0]);
    TASK_CHECK(prev_err != 0.0);
    TASK_CHECK(out[0][0][0][0] == best_code(-0.75 * prev_err, 0.0625, 3));

    twolame_ns_state_destroy(st);
    return 0;
}

static int recurrence_scale_switch(void)
{
    static int levels[2][NSB];
    static double scale[2][NGR][NSB];
    static double x[2][NGR][NBLK][NSB];
    static unsigned int out[2][NGR][NBLK][NSB];
    static unsigned int exp[2][NGR][NBLK][NSB];
    static double err[2][NSB];
    static const double frame_scale[3] = { 1.0, 0.5, 0.25 };
    twolame_ns_state *st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);

    /* Three frames, each with a different transmitted scale.  The
       oracle carries the physical error across all of them; a feedback
       stored as a normalized value could not reproduce these codes. */
    for (int frame = 0; frame < 3; frame++) {
        zero_frames(levels, scale, x, out);
        levels[0][0] = 3;
        for (int g = 0; g < NGR; g++)
            scale[0][g][0] = frame_scale[frame];
        for (int g = 0; g < NGR; g++)
            for (int j = 0; j < NBLK; j++)
                x[0][g][j][0] = 0.45 * sin(0.8 * j + 1.7 * frame) + 0.1 * frame;

        twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
        memset(exp, 0, sizeof(exp));
        sim_apply(1, 1, 1, 0.5, levels, scale, x, exp, err);
        for (int g = 0; g < NGR; g++)
            for (int j = 0; j < NBLK; j++)
                TASK_CHECK(out[0][g][j][0] == exp[0][g][j][0]);
    }

    /* Within one frame the three SCFSI groups can also carry different
       scales; the recurrence stays in physical units at the transition. */
    zero_frames(levels, scale, x, out);
    levels[0][0] = 3;
    scale[0][0][0] = 1.0;
    scale[0][1][0] = 0.5;
    scale[0][2][0] = 0.25;
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++)
            x[0][g][j][0] = 0.4 * cos(0.6 * j + g);
    twolame_ns_state_destroy(st);
    st = twolame_ns_state_create();
    twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
    memset(err, 0, sizeof(err));
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 1, 1, 0.5, levels, scale, x, exp, err);
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++)
            TASK_CHECK(out[0][g][j][0] == exp[0][g][j][0]);

    twolame_ns_state_destroy(st);
    return 0;
}

static int recurrence_levels_recovery(void)
{
    static int levels[2][NSB];
    static double scale[2][NGR][NSB];
    static double x[2][NGR][NBLK][NSB];
    static unsigned int out[2][NGR][NBLK][NSB];
    static unsigned int exp[2][NGR][NBLK][NSB];
    static double err[2][NSB];
    static const int try_levels[4] = { 5, 9, 7, 15 };
    twolame_ns_state *st;

    /* Grouped (5, 9) and non-grouped (7, 15) quantizers, every emitted
       code must match the independent argmin and stay within range. */
    for (unsigned li = 0; li < 4; li++) {
        int L = try_levels[li];
        st = twolame_ns_state_create();
        TASK_CHECK(st != NULL);
        zero_frames(levels, scale, x, out);
        levels[0][0] = L;
        for (int g = 0; g < NGR; g++)
            scale[0][g][0] = 0.8;
        for (int g = 0; g < NGR; g++)
            for (int j = 0; j < NBLK; j++)
                x[0][g][j][0] = 0.7 * sin(0.9 * j + 1.3 * g + li);

        twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
        memset(err, 0, sizeof(err));
        memset(exp, 0, sizeof(exp));
        sim_apply(1, 1, 1, 0.5, levels, scale, x, exp, err);
        for (int g = 0; g < NGR; g++)
            for (int j = 0; j < NBLK; j++) {
                TASK_CHECK(out[0][g][j][0] == exp[0][g][j][0]);
                TASK_CHECK((int) out[0][g][j][0] < L);
            }
        twolame_ns_state_destroy(st);
    }

    /* Zero allocation clears the subband history; restoring it later
       restarts from zero feedback.  The independent simulator mirrors
       the clearing across the same sequence of frames. */
    st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);
    zero_frames(levels, scale, x, out);
    levels[0][0] = 3;
    levels[0][1] = 3;
    for (int c = 0; c < 2; c++)
        for (int g = 0; g < NGR; g++) {
            scale[c][g][0] = 1.0;
            scale[c][g][1] = 1.0;
        }
    x[0][0][0][0] = 0.5;
    x[0][0][0][1] = 0.5;
    twolame_ns_apply(st, 1, 2, 2, 0.5, levels, scale, x, out);
    memset(err, 0, sizeof(err));
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 2, 2, 0.5, levels, scale, x, exp, err);
    TASK_CHECK(out[0][0][0][0] == 2);
    TASK_CHECK(out[0][0][0][1] == 2);
    TASK_CHECK(out[0][0][0][1] == exp[0][0][0][1]);

    /* Frame with subband 1 unallocated: its history is cleared while
       subband 0's feedback continues. */
    levels[0][1] = 0;
    memset(x, 0, sizeof(x));
    x[0][0][0][0] = 0.1;
    twolame_ns_apply(st, 1, 2, 2, 0.5, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 2, 2, 0.5, levels, scale, x, exp, err);
    TASK_CHECK(out[0][0][0][0] == exp[0][0][0][0]);
    TASK_CHECK(err[0][1] == 0.0);

    /* Restore subband 1: zero history means target == x on first sample. */
    levels[0][1] = 3;
    memset(x, 0, sizeof(x));
    x[0][0][0][1] = 0.4;
    twolame_ns_apply(st, 1, 2, 2, 0.5, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 2, 2, 0.5, levels, scale, x, exp, err);
    TASK_CHECK(out[0][0][0][1] == exp[0][0][0][1]);
    TASK_CHECK(exp[0][0][0][1] == best_code(0.4, 1.0, 3));

    /* Truncating sblimit to 1 clears subband 1's history as well. */
    memset(x, 0, sizeof(x));
    x[0][0][0][0] = 0.2;
    twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(1, 1, 1, 0.5, levels, scale, x, exp, err);
    TASK_CHECK(out[0][0][0][0] == exp[0][0][0][0]);
    TASK_CHECK(err[0][1] == 0.0);

    twolame_ns_state_destroy(st);
    return 0;
}

/* Exhaustive brute force over every legal code, including the large
   power-of-two quantizers, used to validate the O(1) selector. */
static unsigned int brute_single(double target, double scale, int levels)
{
    unsigned int best = 0;
    double best_cost = 0.0;
    for (int q = 0; q < levels; q++) {
        double d = recon_value(scale, (unsigned int) q, levels) - target;
        double cost = d * d;
        if (q == 0 || cost < best_cost) {
            best_cost = cost;
            best = (unsigned int) q;
        }
    }
    return best;
}

static unsigned int brute_joint(double t0, double s0, double t1, double s1, int levels)
{
    unsigned int best = 0;
    double best_cost = 0.0;
    for (int q = 0; q < levels; q++) {
        double d0 = recon_value(s0, (unsigned int) q, levels) - t0;
        double d1 = recon_value(s1, (unsigned int) q, levels) - t1;
        double cost = d0 * d0 + d1 * d1;
        if (q == 0 || cost < best_cost) {
            best_cost = cost;
            best = (unsigned int) q;
        }
    }
    return best;
}

static int recurrence_brute_force(void)
{
    static int levels[2][NSB];
    static double scale[2][NGR][NSB];
    static double x[2][NGR][NBLK][NSB];
    static unsigned int out[2][NGR][NBLK][NSB];
    /* Every legal Layer II step count, including the 32k/65k levels. */
    static const int all_levels[17] = {
        3, 5, 7, 9, 15, 31, 63, 127, 255, 511, 1023,
        2047, 4095, 8191, 16383, 32767, 65535
    };
    unsigned seed = 0x12345678u;

    for (unsigned li = 0; li < sizeof(all_levels) / sizeof(all_levels[0]); li++) {
        int L = all_levels[li];
        twolame_ns_state *st = twolame_ns_state_create();
        TASK_CHECK(st != NULL);
        zero_frames(levels, scale, x, out);
        levels[0][0] = L;
        seed = seed * 1103515245u + 12345u;
        double S = 0.001 + 2.0 * (double) (seed & 0xffffu) / 65535.0;
        for (int g = 0; g < NGR; g++)
            scale[0][g][0] = S;
        /* Targets spread well beyond the reconstruction range so both
           saturated endpoints and interior codes are exercised. */
        for (int j = 0; j < NBLK; j++) {
            seed = seed * 1103515245u + 12345u;
            double span = 4.0 * S * (double) L / (double) (L - 1);
            x[0][0][j][0] = span * ((double) (seed & 0xffffu) / 65535.0 - 0.5);
        }
        twolame_ns_apply(st, 1, 1, 1, 0.5, levels, scale, x, out);
        twolame_ns_log lg;
        twolame_ns_state_get_log(st, &lg);
        TASK_CHECK(lg.count == NGR * NBLK);
        for (unsigned idx = 0; idx < lg.count; idx++) {
            const twolame_ns_record *r = &lg.record[idx];
            TASK_CHECK(r->levels == L);
            TASK_CHECK(out[0][r->gr][r->j][r->sb] == r->code);
            TASK_CHECK(r->code == brute_single(r->target, r->scale, L));
            TASK_CHECK((int) r->code < L);
        }
        twolame_ns_state_destroy(st);
    }

    /* Joint brute-force equivalence across the level range. */
    for (unsigned li = 0; li < sizeof(all_levels) / sizeof(all_levels[0]); li++) {
        int L = all_levels[li];
        twolame_ns_state *st = twolame_ns_state_create();
        TASK_CHECK(st != NULL);
        zero_frames(levels, scale, x, out);
        levels[0][0] = levels[1][0] = L;
        seed = seed * 1103515245u + 12345u;
        double s0 = 0.001 + 2.0 * (double) (seed & 0xffffu) / 65535.0;
        seed = seed * 1103515245u + 12345u;
        double s1 = 0.001 + 2.0 * (double) (seed & 0xffffu) / 65535.0;
        for (int g = 0; g < NGR; g++) {
            scale[0][g][0] = s0;
            scale[1][g][0] = s1;
        }
        for (int j = 0; j < NBLK; j++) {
            seed = seed * 1103515245u + 12345u;
            x[0][0][j][0] = 3.0 * ((double) (seed & 0xffffu) / 65535.0 - 0.5);
            seed = seed * 1103515245u + 12345u;
            x[1][0][j][0] = 3.0 * ((double) (seed & 0xffffu) / 65535.0 - 0.5);
        }
        twolame_ns_apply(st, 2, 1, 0, 0.5, levels, scale, x, out);
        twolame_ns_log lg;
        twolame_ns_state_get_log(st, &lg);
        TASK_CHECK(lg.count == 2 * NGR * NBLK);
        for (unsigned idx = 0; idx < lg.count; idx += 2) {
            const twolame_ns_record *r0 = &lg.record[idx];
            const twolame_ns_record *r1 = &lg.record[idx + 1];
            TASK_CHECK(r0->ch == 0 && r1->ch == 1);
            TASK_CHECK(r0->code == r1->code);
            unsigned int expect = brute_joint(r0->target, r0->scale, r1->target, r1->scale, L);
            TASK_CHECK(r0->code == expect);
            TASK_CHECK(out[0][r0->gr][r0->j][0] == expect);
            TASK_CHECK(out[1][r0->gr][r0->j][0] == expect);
        }
        twolame_ns_state_destroy(st);
    }
    return 0;
}

/*************************** joint group ***************************/

static int joint_shared_code(void)
{
    static int levels[2][NSB];
    static double scale[2][NGR][NSB];
    static double x[2][NGR][NBLK][NSB];
    static unsigned int out[2][NGR][NBLK][NSB];
    static unsigned int exp[2][NGR][NBLK][NSB];
    static double err[2][NSB];
    twolame_ns_state *st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);

    /* nch = 2, sblimit = 1, jsbound = 0 -> the only band is joint. */
    zero_frames(levels, scale, x, out);
    levels[0][0] = levels[1][0] = 3;
    scale[0][0][0] = scale[1][0][0] = 1.0;
    x[0][0][0][0] = 0.5;
    x[1][0][0][0] = -0.5;

    twolame_ns_apply(st, 2, 1, 0, 0.5, levels, scale, x, out);
    memset(err, 0, sizeof(err));
    memset(exp, 0, sizeof(exp));
    sim_apply(2, 1, 0, 0.5, levels, scale, x, exp, err);

    /* Hand calculation at the first sample: q = 0 cost 25/18,
       q = 1 cost 1/2, q = 2 cost 25/18 -> shared q = 1. */
    TASK_CHECK(out[0][0][0][0] == 1);
    TASK_CHECK(out[1][0][0][0] == 1);
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++) {
            TASK_CHECK(out[0][g][j][0] == exp[0][g][j][0]);
            TASK_CHECK(out[1][g][j][0] == exp[1][g][j][0]);
            TASK_CHECK(out[0][g][j][0] == out[1][g][j][0]);
        }

    /* Each channel keeps its own physical error going into frame 2. */
    memset(x, 0, sizeof(x));
    x[0][0][0][0] = 0.5;
    x[1][0][0][0] = -0.5;
    twolame_ns_apply(st, 2, 1, 0, 0.5, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(2, 1, 0, 0.5, levels, scale, x, exp, err);
    TASK_CHECK(out[0][0][0][0] == exp[0][0][0][0]);
    TASK_CHECK(out[1][0][0][0] == exp[1][0][0][0]);
    TASK_CHECK(out[0][0][0][0] == out[1][0][0][0]);
    /* Anti-phase inputs keep two distinct histories that are exact
       opposites: one shared code, two per-channel error states. */
    TASK_CHECK(err[0][0] != 0.0 && err[1][0] != 0.0);
    TASK_CHECK(approx(err[0][0], -err[1][0]));

    twolame_ns_state_destroy(st);
    return 0;
}

static int joint_independent_scales(void)
{
    static int levels[2][NSB];
    static double scale[2][NGR][NSB];
    static double x[2][NGR][NBLK][NSB];
    static unsigned int out[2][NGR][NBLK][NSB];
    static unsigned int exp[2][NGR][NBLK][NSB];
    static double err[2][NSB];
    twolame_ns_state *st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);

    zero_frames(levels, scale, x, out);
    levels[0][0] = levels[1][0] = 5;
    for (int g = 0; g < NGR; g++) {
        scale[0][g][0] = 1.0;       /* left transmitted scale */
        scale[1][g][0] = 0.25;      /* right transmitted scale */
    }
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++) {
            x[0][g][j][0] = 0.37 * sin(0.5 * j + g);
            x[1][g][j][0] = -0.31 * cos(0.4 * j + g);
        }

    twolame_ns_apply(st, 2, 1, 0, 0.75, levels, scale, x, out);
    memset(err, 0, sizeof(err));
    memset(exp, 0, sizeof(exp));
    sim_apply(2, 1, 0, 0.75, levels, scale, x, exp, err);
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++) {
            TASK_CHECK(out[0][g][j][0] == exp[0][g][j][0]);
            TASK_CHECK(out[1][g][j][0] == exp[1][g][j][0]);
            TASK_CHECK(out[0][g][j][0] == out[1][g][j][0]);  /* one shared q */
        }
    /* The two channels' histories diverge because their scales differ. */
    TASK_CHECK(!approx(err[0][0], err[1][0]));

    twolame_ns_state_destroy(st);
    return 0;
}

static int joint_boundary_migration(void)
{
    static int levels[2][NSB];
    static double scale[2][NGR][NSB];
    static double x[2][NGR][NBLK][NSB];
    static unsigned int out[2][NGR][NBLK][NSB];
    static unsigned int exp[2][NGR][NBLK][NSB];
    static double err[2][NSB];
    twolame_ns_state *st = twolame_ns_state_create();
    TASK_CHECK(st != NULL);

    /* Frame 1: ordinary stereo (jsbound == sblimit == 2). */
    zero_frames(levels, scale, x, out);
    levels[0][0] = levels[1][0] = 3;
    levels[0][1] = levels[1][1] = 3;
    for (int c = 0; c < 2; c++)
        for (int g = 0; g < NGR; g++) {
            scale[c][g][0] = 1.0;
            scale[c][g][1] = 1.0;
        }
    for (int c = 0; c < 2; c++)
        for (int g = 0; g < NGR; g++)
            for (int j = 0; j < NBLK; j++) {
                x[c][g][j][0] = (c == 0 ? 0.42 : -0.42) * sin(0.6 * j + g);
                x[c][g][j][1] = (c == 0 ? 0.33 : -0.27) * cos(0.5 * j + g);
            }
    twolame_ns_apply(st, 2, 2, 2, 0.5, levels, scale, x, out);
    memset(err, 0, sizeof(err));
    memset(exp, 0, sizeof(exp));
    sim_apply(2, 2, 2, 0.5, levels, scale, x, exp, err);
    for (int c = 0; c < 2; c++)
        for (int g = 0; g < NGR; g++)
            for (int j = 0; j < NBLK; j++)
                for (int sb = 0; sb < 2; sb++)
                    TASK_CHECK(out[c][g][j][sb] == exp[c][g][j][sb]);

    /* Frame 2: the same two bands move into the joint region
       (jsbound = 0).  Feedback must stay attached to each original
       channel/subband pair, which the seeded oracle verifies. */
    memset(x, 0, sizeof(x));
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++) {
            x[0][g][j][0] = 0.2 * sin(0.4 * j + g);
            x[1][g][j][0] = -0.2 * cos(0.4 * j + g);
            x[0][g][j][1] = 0.15 * sin(0.3 * j);
            x[1][g][j][1] = -0.15 * cos(0.3 * j);
        }
    twolame_ns_apply(st, 2, 2, 0, 0.5, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(2, 2, 0, 0.5, levels, scale, x, exp, err);
    for (int c = 0; c < 2; c++)
        for (int g = 0; g < NGR; g++)
            for (int j = 0; j < NBLK; j++)
                for (int sb = 0; sb < 2; sb++) {
                    TASK_CHECK(out[c][g][j][sb] == exp[c][g][j][sb]);
                    /* Both bands are joint here: one shared code word. */
                    TASK_CHECK(out[0][g][j][sb] == out[1][g][j][sb]);
                }

    /* Frame 3: move back to ordinary stereo; the per-channel histories
       created while joint remain owned by their original channel. */
    memset(x, 0, sizeof(x));
    for (int g = 0; g < NGR; g++)
        for (int j = 0; j < NBLK; j++) {
            x[0][g][j][0] = 0.3 * sin(j);
            x[1][g][j][0] = -0.25 * cos(j);
        }
    twolame_ns_apply(st, 2, 2, 2, 0.5, levels, scale, x, out);
    memset(exp, 0, sizeof(exp));
    sim_apply(2, 2, 2, 0.5, levels, scale, x, exp, err);
    for (int c = 0; c < 2; c++)
        for (int g = 0; g < NGR; g++)
            for (int j = 0; j < NBLK; j++)
                TASK_CHECK(out[c][g][j][0] == exp[c][g][j][0]);

    twolame_ns_state_destroy(st);
    return 0;
}

/*************************** stream group **************************/

typedef struct {
    const unsigned char *d;
    size_t len;
    size_t pos;             /* bit position */
} bit_reader;

static unsigned int br_get(bit_reader *br, int n)
{
    unsigned int v = 0;
    TASK_CHECK(br->pos + (size_t) n <= br->len * 8);
    for (int i = 0; i < n; i++) {
        size_t bit = br->pos++;
        unsigned int b = (br->d[bit >> 3] >> (7 - (bit & 7))) & 1u;
        v = (v << 1) | b;
    }
    return v;
}

typedef struct {
    int nch, sblimit, jsbound, tablenum, version;
    int ba[2][NSB];
    int scfsi[2][NSB];
    int sf[2][NGR][NSB];
    unsigned int code[2][NGR][NBLK][NSB];
    int grouped_seen;
    int plain_seen;
} parsed_frame;

static int pick_table(int version, int br_per_ch, int sfrq)
{
    if (version == TWOLAME_MPEG2)
        return 4;
    if ((sfrq == 48 && br_per_ch >= 56) || (br_per_ch >= 56 && br_per_ch <= 80))
        return 0;
    if (sfrq != 48 && br_per_ch >= 96)
        return 1;
    if (sfrq != 32 && br_per_ch <= 48)
        return 2;
    return 3;
}

static int parse_frame(const unsigned char *data, size_t len, int bitrate, int samplerate,
                       parsed_frame *pf)
{
    static const int jsb_table[4] = { 4, 8, 12, 16 };
    bit_reader br = { data, len, 0 };
    TASK_CHECK(br_get(&br, 12) == 0xfff);
    pf->version = (int) br_get(&br, 1);
    TASK_CHECK(br_get(&br, 2) == 2);    /* Layer II */
    int crc = !br_get(&br, 1);
    int bri = (int) br_get(&br, 4);
    int sri = (int) br_get(&br, 2);
    br_get(&br, 1);                     /* padding */
    br_get(&br, 1);                     /* private */
    int mode = (int) br_get(&br, 2);
    int mode_ext = (int) br_get(&br, 2);
    br_get(&br, 4);                     /* copyright/original/emphasis */
    (void) bri;
    (void) sri;

    pf->nch = (mode == TWOLAME_MONO) ? 1 : 2;
    int sfrq = samplerate / 1000;
    pf->tablenum = pick_table(pf->version, bitrate / pf->nch, sfrq);
    pf->sblimit = t_sblimit[pf->tablenum];
    pf->jsbound = (mode == TWOLAME_JOINT_STEREO) ? jsb_table[mode_ext] : pf->sblimit;

    if (crc)
        br.pos += 16;

    memset(pf->ba, 0, sizeof(pf->ba));
    memset(pf->scfsi, 0, sizeof(pf->scfsi));
    memset(pf->sf, 0, sizeof(pf->sf));
    memset(pf->code, 0, sizeof(pf->code));
    pf->grouped_seen = 0;
    pf->plain_seen = 0;

    /* Bit allocation. */
    for (int sb = 0; sb < pf->sblimit; sb++) {
        int channels = (sb < pf->jsbound) ? pf->nch : 1;
        for (int ch = 0; ch < channels; ch++) {
            int thisline = t_line[pf->tablenum][sb];
            pf->ba[ch][sb] = (int) br_get(&br, t_nbal[thisline]);
            if (channels == 1 && pf->nch == 2)
                pf->ba[1][sb] = pf->ba[0][sb];
        }
    }
    /* SCFSI. */
    for (int sb = 0; sb < pf->sblimit; sb++)
        for (int ch = 0; ch < pf->nch; ch++)
            if (pf->ba[ch][sb])
                pf->scfsi[ch][sb] = (int) br_get(&br, 2);
    /* Scale factors. */
    for (int sb = 0; sb < pf->sblimit; sb++)
        for (int ch = 0; ch < pf->nch; ch++)
            if (pf->ba[ch][sb]) {
                int pat = pf->scfsi[ch][sb];
                pf->sf[ch][0][sb] = (int) br_get(&br, 6);
                if (pat == 0) {
                    pf->sf[ch][1][sb] = (int) br_get(&br, 6);
                    pf->sf[ch][2][sb] = (int) br_get(&br, 6);
                } else if (pat == 2) {
                    pf->sf[ch][1][sb] = pf->sf[ch][2][sb] = pf->sf[ch][0][sb];
                } else {
                    pf->sf[ch][2][sb] = (int) br_get(&br, 6);
                    if (pat == 1)
                        pf->sf[ch][1][sb] = pf->sf[ch][0][sb];
                    else
                        pf->sf[ch][1][sb] = pf->sf[ch][2][sb];
                }
            }
    /* Subband sample code words, in transmission order. */
    for (int gr = 0; gr < NGR; gr++)
        for (int j = 0; j < NBLK; j += 3)
            for (int sb = 0; sb < pf->sblimit; sb++) {
                int channels = (sb < pf->jsbound) ? pf->nch : 1;
                for (int ch = 0; ch < channels; ch++) {
                    if (!pf->ba[ch][sb])
                        continue;
                    int thisline = t_line[pf->tablenum][sb];
                    int qci = t_step_index[thisline][pf->ba[ch][sb]];
                    int L = t_steps[qci];
                    if (t_group[qci] == 3) {
                        pf->plain_seen = 1;
                        for (int k = 0; k < 3; k++)
                            pf->code[ch][gr][j + k][sb] = br_get(&br, t_bits[qci]);
                    } else {
                        pf->grouped_seen = 1;
                        unsigned int V = br_get(&br, t_bits[qci]);
                        unsigned int rem = V;
                        pf->code[ch][gr][j][sb] = rem % (unsigned) L;
                        rem /= (unsigned) L;
                        pf->code[ch][gr][j + 1][sb] = rem % (unsigned) L;
                        rem /= (unsigned) L;
                        pf->code[ch][gr][j + 2][sb] = rem;
                        /* Round trip of the grouped Layer II syntax. */
                        TASK_CHECK(V == pf->code[ch][gr][j][sb]
                                   + (unsigned) L * pf->code[ch][gr][j + 1][sb]
                                   + (unsigned) L * (unsigned) L *
                                   pf->code[ch][gr][j + 2][sb]);
                    }
                    /* A joint band sends one code word shared by both
                       channels. */
                    if (channels == 1 && pf->nch == 2)
                        for (int k = 0; k < 3; k++)
                            pf->code[1][gr][j + k][sb] = pf->code[0][gr][j + k][sb];
                }
            }
    return 0;
}

static twolame_options *stream_options(int nch, int samplerate, int bitrate, int mode,
                                       double beta)
{
    twolame_options *o = twolame_init();
    if (o == NULL)
        return NULL;
    if (twolame_set_num_channels(o, nch) != 0
        || twolame_set_in_samplerate(o, samplerate) != 0
        || twolame_set_out_samplerate(o, samplerate) != 0
        || twolame_set_bitrate(o, bitrate) != 0
        || twolame_set_mode(o, mode) != 0
        || twolame_set_verbosity(o, 0) != 0) {
        twolame_close(&o);
        return NULL;
    }
    if (beta > 0.0 && twolame_set_noise_shaping(o, beta) != 0) {
        twolame_close(&o);
        return NULL;
    }
    if (twolame_init_params(o) != 0) {
        twolame_close(&o);
        return NULL;
    }
    return o;
}

static unsigned int joint_best_code(double t0, double S0, double t1, double S1, int L)
{
    unsigned int best = 0;
    double best_cost = 0.0;
    for (int q = 0; q < L; q++) {
        double d0 = recon_value(S0, (unsigned int) q, L) - t0;
        double d1 = recon_value(S1, (unsigned int) q, L) - t1;
        double cost = d0 * d0 + d1 * d1;
        if (q == 0 || cost < best_cost) {
            best_cost = cost;
            best = (unsigned int) q;
        }
    }
    return best;
}

static int check_frame_against_log(const parsed_frame *pf, const twolame_ns_log *log,
                                   double beta, double eprev[2][NSB])
{
    unsigned int k = 0;
    for (int gr = 0; gr < NGR; gr++)
        for (int j = 0; j < NBLK; j++)
            for (int sb = 0; sb < pf->sblimit; sb++) {
                int joint = (pf->nch == 2 && sb >= pf->jsbound);
                int channels = joint ? 2 : pf->nch;
                for (int ch = 0; ch < channels; ch++) {
                    if (joint && ch == 1)
                        continue;   /* both records handled at ch == 0 */
                    if (!pf->ba[ch][sb])
                        continue;
                    TASK_CHECK(k < log->count);
                    const twolame_ns_record *r = &log->record[k++];
                    int thisline = t_line[pf->tablenum][sb];
                    int qci = t_step_index[thisline][pf->ba[ch][sb]];
                    int L = t_steps[qci];
                    double S = t_scalefactor[pf->sf[ch][gr][sb]];

                    TASK_CHECK(r->ch == ch);
                    TASK_CHECK(r->gr == gr);
                    TASK_CHECK(r->j == j);
                    TASK_CHECK(r->sb == sb);
                    TASK_CHECK(r->levels == L);
                    TASK_CHECK(r->joint == joint);
                    TASK_CHECK(approx(r->scale, S));

                    /* Code word actually carried in the bitstream. */
                    TASK_CHECK(r->code == pf->code[ch][gr][j][sb]);
                    TASK_CHECK((int) r->code < L);

                    /* Independent recurrence from the observed input. */
                    double target = r->x - beta * eprev[ch][sb];
                    TASK_CHECK(approx(r->target, target));
                    double rv = recon_value(S, r->code, L);
                    TASK_CHECK(approx(r->recon, rv));
                    double e = rv - target;
                    TASK_CHECK(approx(r->error, e));

                    if (joint) {
                        /* The joint band emits one shared code, scored
                           against the two channels' squared error sum.
                           The right-channel record follows immediately. */
                        TASK_CHECK(ch == 0);
                        TASK_CHECK(k < log->count);
                        const twolame_ns_record *r1 = &log->record[k++];
                        double S1 = t_scalefactor[pf->sf[1][gr][sb]];
                        double target1 = r1->x - beta * eprev[1][sb];
                        TASK_CHECK(r1->ch == 1 && r1->joint);
                        TASK_CHECK(approx(r1->target, target1));
                        TASK_CHECK(r1->code == r->code);  /* one shared q */
                        TASK_CHECK(r->code ==
                                   joint_best_code(target, S, target1, S1, L));
                        double rv1 = recon_value(S1, r1->code, L);
                        TASK_CHECK(approx(r1->recon, rv1));
                        double e1 = rv1 - target1;
                        TASK_CHECK(approx(r1->error, e1));
                        eprev[0][sb] = e;
                        eprev[1][sb] = e1;
                    } else {
                        TASK_CHECK(r->code == best_code(target, S, L));
                        eprev[ch][sb] = e;
                    }
                }
            }
    TASK_CHECK(k == log->count);
    return 0;
}

static int stream_parse_feedback(void)
{
    static twolame_ns_log log;
    static double eprev[2][NSB];
    static short pcm[1152 * 2];
    static unsigned char out[16384];
    twolame_options *o = stream_options(2, 44100, 64, TWOLAME_JOINT_STEREO, 0.75);
    TASK_CHECK(o != NULL);

    for (int i = 0; i < 1152; i++) {
        pcm[2 * i] = (short) (16000.0 * sin(i * 0.031) + 3000.0 * sin(i * 0.17));
        pcm[2 * i + 1] = (short) (12000.0 * sin(i * 0.047) - 2500.0 * cos(i * 0.11));
    }

    int n = twolame_encode_buffer_interleaved(o, pcm, 1152, out, sizeof(out));
    TASK_CHECK(n > 4);
    twolame_ns_get_log(o, &log);
    TASK_CHECK(log.count > 0);

    static parsed_frame pf;
    TASK_CHECK(parse_frame(out, (size_t) n, 64, 44100, &pf) == 0);
    TASK_CHECK(pf.nch == 2);
    TASK_CHECK(pf.grouped_seen);       /* 3/5/9-level grouped words exist */
    TASK_CHECK(pf.plain_seen);          /* non-grouped words exist too */

    memset(eprev, 0, sizeof(eprev));
    TASK_CHECK(check_frame_against_log(&pf, &log, 0.75, eprev) == 0);

    /* A second frame proves feedback crosses the frame boundary and the
       observation log is refreshed per frame. */
    for (int i = 0; i < 1152; i++) {
        pcm[2 * i] = (short) (9000.0 * sin(i * 0.021 + 1.3));
        pcm[2 * i + 1] = (short) (14000.0 * sin(i * 0.041 - 0.7));
    }
    int n2 = twolame_encode_buffer_interleaved(o, pcm, 1152, out, sizeof(out));
    TASK_CHECK(n2 > 4);
    twolame_ns_get_log(o, &log);
    TASK_CHECK(log.count > 0);
    static parsed_frame pf2;
    TASK_CHECK(parse_frame(out, (size_t) n2, 64, 44100, &pf2) == 0);
    TASK_CHECK(check_frame_against_log(&pf2, &log, 0.75, eprev) == 0);

    /* With shaping off, the same input keeps the same frame length and
       bit allocations but emits different sample code words, proving the
       feedback changes the real quantizer rather than the frame layout. */
    twolame_options *oz = stream_options(2, 44100, 64, TWOLAME_JOINT_STEREO, 0.0);
    TASK_CHECK(oz != NULL);
    static short pcm0[1152 * 2];
    for (int i = 0; i < 1152; i++) {
        pcm0[2 * i] = (short) (16000.0 * sin(i * 0.031) + 3000.0 * sin(i * 0.17));
        pcm0[2 * i + 1] = (short) (12000.0 * sin(i * 0.047) - 2500.0 * cos(i * 0.11));
    }
    static unsigned char outz[16384];
    int nz = twolame_encode_buffer_interleaved(oz, pcm0, 1152, outz, sizeof(outz));
    TASK_CHECK(nz == n);
    static parsed_frame pfz;
    TASK_CHECK(parse_frame(outz, (size_t) nz, 64, 44100, &pfz) == 0);
    int alloc_same = 1, code_diff = 0, sf_same = 1;
    for (int sb = 0; sb < pf.sblimit; sb++)
        for (int ch = 0; ch < 2; ch++) {
            if (pf.ba[ch][sb] != pfz.ba[ch][sb])
                alloc_same = 0;
            for (int g = 0; g < NGR; g++) {
                if (pf.sf[ch][g][sb] != pfz.sf[ch][g][sb])
                    sf_same = 0;
                for (int jj = 0; jj < NBLK; jj++)
                    if (pf.code[ch][g][jj][sb] != pfz.code[ch][g][jj][sb])
                        code_diff = 1;
            }
        }
    TASK_CHECK(alloc_same);
    TASK_CHECK(sf_same);
    TASK_CHECK(code_diff);
    twolame_close(&oz);

    twolame_close(&o);
    return 0;
}

static int stream_mpeg2_lsf(void)
{
    static twolame_ns_log log;
    static double eprev[2][NSB];
    static short pcm[1152];
    static unsigned char out[16384];
    twolame_options *o = stream_options(1, 22050, 48, TWOLAME_MONO, 0.75);
    TASK_CHECK(o != NULL);

    for (int i = 0; i < 1152; i++)
        pcm[i] = (short) (15000.0 * sin(i * 0.053) + 2000.0 * sin(i * 0.23));

    int n = twolame_encode_buffer(o, pcm, pcm, 1152, out, sizeof(out));
    TASK_CHECK(n > 4);
    TASK_CHECK((out[1] & 0xe0) == 0xe0);    /* MPEG-2 LSF, Layer II */
    twolame_ns_get_log(o, &log);
    TASK_CHECK(log.count > 0);

    static parsed_frame pf;
    TASK_CHECK(parse_frame(out, (size_t) n, 48, 22050, &pf) == 0);
    TASK_CHECK(pf.version == TWOLAME_MPEG2);
    TASK_CHECK(pf.tablenum == 4);
    TASK_CHECK(pf.nch == 1);
    TASK_CHECK(pf.grouped_seen);

    memset(eprev, 0, sizeof(eprev));
    TASK_CHECK(check_frame_against_log(&pf, &log, 0.75, eprev) == 0);
    twolame_close(&o);
    return 0;
}

static void make_pcm(short *interleaved, short *left, short *right, int total, int nch)
{
    for (int i = 0; i < total; i++) {
        short l = (short) (14000.0 * sin(i * 0.029) + 4000.0 * sin(i * 0.13));
        short r = (short) (11000.0 * sin(i * 0.043 + 0.6) - 3000.0 * cos(i * 0.09));
        if (nch == 2) {
            interleaved[2 * i] = l;
            interleaved[2 * i + 1] = r;
            left[i] = l;
            right[i] = r;
        } else {
            interleaved[i] = l;
            left[i] = l;
        }
    }
}

static int stream_determinism(void)
{
    enum { TOTAL = 1152 * 4 + 500 };
    static short il[TOTAL * 2], left[TOTAL], right[TOTAL];
    static unsigned char a[32768], b[32768], c[32768], d[32768], e[32768];
    make_pcm(il, left, right, TOTAL, 2);

    twolame_options *o1 = stream_options(2, 44100, 64, TWOLAME_JOINT_STEREO, 0.75);
    twolame_options *o2 = stream_options(2, 44100, 64, TWOLAME_JOINT_STEREO, 0.75);
    TASK_CHECK(o1 != NULL && o2 != NULL);

    /* Whole buffer vs irregular chunks must be byte identical. */
    int na = twolame_encode_buffer_interleaved(o1, il, TOTAL, a, sizeof(a));
    TASK_CHECK(na > 0);
    int pos = 0, nb = 0;
    static const int chunks[] = { 137, 1000, 1153, 77, 2048 };
    for (unsigned ci = 0; pos < TOTAL; ci++) {
        int m = chunks[ci % 5];
        if (m > TOTAL - pos)
            m = TOTAL - pos;
        int k = twolame_encode_buffer_interleaved(o2, il + pos * 2, m, b + nb,
                                                  (int) sizeof(b) - nb);
        TASK_CHECK(k >= 0);
        nb += k;
        pos += m;
    }
    TASK_CHECK(na == nb);
    TASK_CHECK(memcmp(a, b, (size_t) na) == 0);

    /* Planar API must match the interleaved API. */
    twolame_options *o3 = stream_options(2, 44100, 64, TWOLAME_JOINT_STEREO, 0.75);
    int nc = twolame_encode_buffer(o3, left, right, TOTAL, c, sizeof(c));
    TASK_CHECK(nc == na);
    TASK_CHECK(memcmp(a, c, (size_t) na) == 0);

    /* Two instances driven with interleaved calls emit the same bytes. */
    twolame_options *p1 = stream_options(2, 44100, 64, TWOLAME_JOINT_STEREO, 0.75);
    twolame_options *p2 = stream_options(2, 44100, 64, TWOLAME_JOINT_STEREO, 0.75);
    int nd1 = 0, nd2 = 0;
    for (int base = 0; base < TOTAL; base += 333) {
        int m = TOTAL - base < 333 ? TOTAL - base : 333;
        int k1 = twolame_encode_buffer_interleaved(p1, il + base * 2, m, d + nd1,
                                                   (int) sizeof(d) - nd1);
        int k2 = twolame_encode_buffer_interleaved(p2, il + base * 2, m, e + nd2,
                                                   (int) sizeof(e) - nd2);
        TASK_CHECK(k1 == k2);
        nd1 += k1;
        nd2 += k2;
    }
    TASK_CHECK(nd1 == na);
    TASK_CHECK(memcmp(d, a, (size_t) nd1) == 0);
    TASK_CHECK(memcmp(e, a, (size_t) nd2) == 0);

    /* Flush advances exactly one padding frame; a repeat flush is a
       no-op and must not move the feedback state again. */
    int fa = twolame_encode_flush(o1, a + na, (int) sizeof(a) - na);
    TASK_CHECK(fa > 0);
    static twolame_ns_log log1, log2;
    twolame_ns_get_log(o1, &log1);
    TASK_CHECK(log1.count > 0);
    int fa2 = twolame_encode_flush(o1, a + na + fa, (int) sizeof(a) - na - fa);
    TASK_CHECK(fa2 == 0);
    twolame_ns_get_log(o1, &log2);
    TASK_CHECK(log2.count == log1.count);
    TASK_CHECK(memcmp(log2.record, log1.record,
                      log1.count * sizeof(log1.record[0])) == 0);

    int fb = twolame_encode_flush(o2, b + nb, (int) sizeof(b) - nb);
    TASK_CHECK(fb == fa);
    TASK_CHECK(memcmp(a, b, (size_t) (na + fa)) == 0);
    int fc = twolame_encode_flush(o3, c + nc, (int) sizeof(c) - nc);
    TASK_CHECK(fc == fa);
    TASK_CHECK(memcmp(a, c, (size_t) (na + fa)) == 0);
    twolame_encode_flush(p1, d + nd1, (int) sizeof(d) - nd1);
    twolame_encode_flush(p2, e + nd2, (int) sizeof(e) - nd2);
    TASK_CHECK(memcmp(d, e, (size_t) (nd1 + fa)) == 0);

    twolame_close(&o1);
    twolame_close(&o2);
    twolame_close(&o3);
    twolame_close(&p1);
    twolame_close(&p2);

    /* beta = 0 follows the original quantizer and matches a stream made
       by an instance on which noise shaping was never enabled. */
    twolame_options *z1 = stream_options(2, 44100, 64, TWOLAME_JOINT_STEREO, 0.0);
    twolame_options *z2 = twolame_init();
    TASK_CHECK(z2 != NULL);
    twolame_set_num_channels(z2, 2);
    twolame_set_in_samplerate(z2, 44100);
    twolame_set_out_samplerate(z2, 44100);
    twolame_set_bitrate(z2, 64);
    twolame_set_mode(z2, TWOLAME_JOINT_STEREO);
    twolame_set_verbosity(z2, 0);
    TASK_CHECK(twolame_init_params(z2) == 0);
    int nz1 = twolame_encode_buffer_interleaved(z1, il, TOTAL, a, sizeof(a));
    int nz2 = twolame_encode_buffer_interleaved(z2, il, TOTAL, b, sizeof(b));
    TASK_CHECK(nz1 == nz2 && nz1 > 0);
    TASK_CHECK(memcmp(a, b, (size_t) nz1) == 0);
    int fz1 = twolame_encode_flush(z1, a + nz1, (int) sizeof(a) - nz1);
    int fz2 = twolame_encode_flush(z2, b + nz2, (int) sizeof(b) - nz2);
    TASK_CHECK(fz1 == fz2);
    TASK_CHECK(memcmp(a, b, (size_t) (nz1 + fz1)) == 0);
    twolame_close(&z1);
    twolame_close(&z2);
    return 0;
}

const struct task_case task_cases[] = {
    {"recurrence", "api_rules", api_rules},
    {"recurrence", "basic", recurrence_basic},
    {"recurrence", "saturation", recurrence_saturation},
    {"recurrence", "scale_switch", recurrence_scale_switch},
    {"recurrence", "levels_recovery", recurrence_levels_recovery},
    {"recurrence", "brute_force", recurrence_brute_force},
    {"joint", "shared_code", joint_shared_code},
    {"joint", "independent_scales", joint_independent_scales},
    {"joint", "boundary_migration", joint_boundary_migration},
    {"stream", "parse_feedback", stream_parse_feedback},
    {"stream", "mpeg2_lsf", stream_mpeg2_lsf},
    {"stream", "determinism", stream_determinism}
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
