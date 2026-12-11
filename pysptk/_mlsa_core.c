/*
 * Pure-C core of the fast MLSA vocoder path; see _mlsa_core.h.
 *
 * The functions below are intentionally free of Python headers so the very
 * same object code can be linked into a standalone test binary and compared
 * against the reference SPTK sources.
 */
#include "_mlsa_core.h"

#include <math.h>
#include <stdlib.h>

/* Pade approximation table, copied verbatim from SPTK _mlsadf.c. */
static const double pade_table[] = {
    1.0,
    1.0, 0.0,
    1.0, 0.0, 0.0,
    1.0, 0.0, 0.0, 0.0,
    1.0, 0.4999273, 0.1067005, 0.01170221, 0.0005656279,
    1.0, 0.4999391, 0.1107098, 0.01369984, 0.0009564853, 0.00003041721,
    1.0, 0.500000157834843, 0.113600112846183, 0.015133367945131,
    0.001258740956606, 0.000062701416552, 0.000001481891776,
    1.0, 0.499802889651314, 0.115274789205577, 0.015997611632083,
    0.001452640362652, 0.000087007832645, 0.000003213962732,
    0.000000057148619
};

int mlf_valid_pade(int pd)
{
    return pd >= 4 && pd <= 7;
}

ptrdiff_t mlf_mlsadf_delay_length(int order, int pd)
{
    return (ptrdiff_t)(3 * (pd + 1) + pd * (order + 2));
}

static const double *pade_coefs(int pd)
{
    return &pade_table[pd * (pd + 1) / 2];
}

/* ------------------------------------------------------------------ */
/* MLSA digital filter, transcribed from SPTK _mlsadf.c                */
/* ------------------------------------------------------------------ */

static double mlsafir(double x, const double *b, const int m,
                      const double a, double *d)
{
    double y = 0.0, aa;
    int i;

    aa = 1 - a * a;

    d[0] = x;
    d[1] = aa * d[0] + a * d[1];

    for (i = 2; i <= m; i++) {
        d[i] = d[i] + a * (d[i + 1] - d[i - 1]);
        y += d[i] * b[i];
    }

    for (i = m + 1; i > 1; i--)
        d[i] = d[i - 1];

    return y;
}

static double mlsadf1(double x, const double *b, const double a,
                      const int pd, double *d, const double *ppade)
{
    double v, out = 0.0, *pt, aa;
    int i;

    aa = 1 - a * a;
    pt = &d[pd + 1];

    for (i = pd; i >= 1; i--) {
        d[i] = aa * pt[i - 1] + a * d[i];
        pt[i] = d[i] * b[1];
        v = pt[i] * ppade[i];

        x += (1 & i) ? v : -v;
        out += v;
    }

    pt[0] = x;
    out += x;

    return out;
}

static double mlsadf2(double x, const double *b, const int m, const double a,
                      const int pd, double *d, const double *ppade)
{
    double v, out = 0.0, *pt;
    int i;

    pt = &d[pd * (m + 2)];

    for (i = pd; i >= 1; i--) {
        pt[i] = mlsafir(pt[i - 1], b, m, a, &d[(i - 1) * (m + 2)]);
        v = pt[i] * ppade[i];

        x += (1 & i) ? v : -v;
        out += v;
    }

    pt[0] = x;
    out += x;

    return out;
}

static double mlsafirt(double x, const double *b, const int m,
                       const double a, double *d)
{
    int i;
    double y = 0.0;

    y = (1.0 - a * a) * d[0];

    d[m] = b[m] * x + a * d[m - 1];
    for (i = m - 1; i > 1; i--)
        d[i] += b[i] * x + a * (d[i - 1] - d[i + 1]);
    d[1] += a * (d[0] - d[2]);

    for (i = 0; i < m; i++)
        d[i] = d[i + 1];

    return y;
}

static double mlsadf2t(double x, const double *b, const int m,
                       const double a, const int pd, double *d,
                       const double *ppade)
{
    double v, out = 0.0, *pt;
    int i;

    pt = &d[pd * (m + 2)];

    for (i = pd; i >= 1; i--) {
        pt[i] = mlsafirt(pt[i - 1], b, m, a, &d[(i - 1) * (m + 2)]);
        v = pt[i] * ppade[i];

        x += (1 & i) ? v : -v;
        out += v;
    }

    pt[0] = x;
    out += x;

    return out;
}

static double mlsadf_sample(double x, const double *b, const int m,
                            const double a, const int pd, double *delay,
                            const double *ppade)
{
    x = mlsadf1(x, b, a, pd, delay, ppade);
    x = mlsadf2(x, b, m, a, pd, &delay[2 * (pd + 1)], ppade);
    return x;
}

static double mlsadft_sample(double x, const double *b, const int m,
                             const double a, const int pd, double *delay,
                             const double *ppade)
{
    x = mlsadf1(x, b, a, pd, delay, ppade);
    x = mlsadf2t(x, b, m, a, pd, &delay[2 * (pd + 1)], ppade);
    return x;
}

void mlf_mlsadf_frame(double *y, const double *source, int flen,
                      const double *prev_b, const double *curr_b,
                      int order, double alpha, int pd, double *delay,
                      int transpose, double *coef, double *slope)
{
    const double *ppade = pade_coefs(pd);
    const int width = order + 1;
    int i, k;

    for (k = 0; k < width; k++) {
        slope[k] = (curr_b[k] - prev_b[k]) / (double)flen;
        coef[k] = prev_b[k];
    }

    for (i = 0; i < flen; i++) {
        double scaled = source[i] * exp(coef[0]);
        if (transpose)
            y[i] = mlsadft_sample(scaled, coef, order, alpha, pd, delay,
                                  ppade);
        else
            y[i] = mlsadf_sample(scaled, coef, order, alpha, pd, delay,
                                 ppade);
        for (k = 0; k < width; k++)
            coef[k] += slope[k];
    }
}

void mlf_mlsadf_utterance(double *y, const double *source, ptrdiff_t nsamp,
                          const double *b, ptrdiff_t nframes,
                          ptrdiff_t width, int hopsize, double alpha,
                          int pd, double *delay, int transpose)
{
    const int order = (int)width - 1;
    double *coef = (double *)malloc((size_t)width * sizeof(double));
    double *slope = (double *)malloc((size_t)width * sizeof(double));
    ptrdiff_t frame;
    ptrdiff_t covered = 0;

    if (coef == NULL || slope == NULL) {
        free(coef);
        free(slope);
        return;
    }

    for (frame = 0; frame < nframes; frame++) {
        ptrdiff_t s = frame * hopsize;
        ptrdiff_t e = s + hopsize;
        const double *curr_b = &b[frame * width];
        const double *prev_b =
            (frame == 0) ? curr_b : &b[(frame - 1) * width];
        if (e > nsamp)
            break;
        mlf_mlsadf_frame(&y[s], &source[s], hopsize, prev_b, curr_b, order,
                         alpha, pd, delay, transpose, coef, slope);
        covered = e;
    }

    for (; covered < nsamp; covered++)
        y[covered] = 0.0;

    free(coef);
    free(slope);
}

/* ------------------------------------------------------------------ */
/* mc2b, transcribed from SPTK _mc2b.c                                 */
/* ------------------------------------------------------------------ */

void mlf_mc2b_inplace(double *base, ptrdiff_t inner, ptrdiff_t n_vec,
                      double alpha)
{
    ptrdiff_t v;
    int m;

    for (v = 0; v < n_vec; v++) {
        double *row = base + v * inner;
        /* b[m] = mc[m] holds implicitly (the last element is unchanged). */
        for (m = (int)inner - 2; m >= 0; m--)
            row[m] = row[m] - alpha * row[m + 1];
    }
}

/* ------------------------------------------------------------------ */
/* Excitation, transcribed from SPTK _excite.c                         */
/* ------------------------------------------------------------------ */

/* Verbatim SPTK implementations, compiled from lib/SPTK. */
extern int mseq(void);
extern double nrandom(unsigned long *next);

void mlf_excite_block(const double *pitch, int n, double *out, int fprd,
                      int iprd, int gauss, int seed)
{
    int i, j, k = 0, fn;
    unsigned long next = (unsigned long)seed;
    double x, p1, p2, inc, pc;

    /* SPTK: srnd() is only consulted for gaussian noise with seed != 1. */
    if (gauss && (seed != 1))
        next = (unsigned long)seed;

    p1 = pitch[0];
    pc = p1;

    for (fn = 1; fn < n; fn++) {
        p2 = pitch[fn];

        if ((p1 != 0.0) && (p2 != 0.0))
            inc = (p2 - p1) * (double)iprd / (double)fprd;
        else {
            inc = 0.0;
            pc = p2;
            p1 = 0.0;
        }

        for (j = fprd, i = (iprd + 1) / 2; j--;) {
            if (p1 == 0.0) {
                if (gauss)
                    x = nrandom(&next);
                else
                    x = (double)mseq();
            } else {
                if ((pc += 1.0) >= p1) {
                    x = sqrt(p1);
                    pc = pc - p1;
                } else {
                    x = 0.0;
                }
            }
            out[k++] = x;

            if (!--i) {
                p1 += inc;
                i = iprd;
            }
        }
        p1 = p2;
    }
}
