/* ----------------------------------------------------------------- */
/*  Fused batch MLSA synthesis kernel for pysptk                      */
/*                                                                   */
/*  This file implements the sample-by-sample work that               */
/*  ``pysptk.synthesis.Synthesizer.synthesis`` performs in Python    */
/*  (coefficient interpolation + excitation gain + MLSA filtering)    */
/*  as a single streaming C loop.  It calls the exact same SPTK      */
/*  ``mlsadf`` / ``mlsadft`` routines as the per-sample bindings,    */
/*  so the filter arithmetic and the persistent delay state are      */
/*  unchanged.                                                        */
/* ----------------------------------------------------------------- */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <SPTK.h>

#include "mlsa_batch.h"

/* Same formula as ``pysptk._sptk.mlsadf_delay_length``. */
int mlsa_batch_delay_length(int order, int pd)
{
    return 3 * (pd + 1) + pd * (order + 2);
}

/*
 * Fused MLSA synthesis over a whole ``Synthesizer.synthesis`` call.
 *
 * Parameters
 * ----------
 * src, src_is_float : source excitation samples (float if
 *                      ``src_is_float`` is nonzero, double otherwise).
 * b                 : ``n_frames`` rows of ``order + 1`` MLSA
 *                      coefficients, C-contiguous row-major (float64).
 * n_frames, order   : number of coefficient frames and cepstral order.
 * hop               : frame hop in samples.
 * alpha, pd         : MLSA all-pass constant and Pade order (4..7).
 * delay             : filter delay state, ``mlsa_batch_delay_length``
 *                      doubles; mutated in place so the same object
 *                      keeps state across calls (segment continuity).
 * transpose         : 0 -> ``mlsadf`` (normal), nonzero -> ``mlsadft``.
 * out, out_is_float : output buffer with ``n_src`` elements of the same
 *                      precision as the source; uncovered tail samples
 *                      are expected to be zero by the caller.
 * n_src             : number of source samples.
 *
 * Returns the number of samples written, or -1 on invalid arguments.
 *
 * The frame scheduling and coefficient interpolation are kept
 * byte-for-byte equivalent to the Python implementation:
 *   slope[k]  = (curr[k] - prev[k]) / hop
 *   coef      = prev
 *   each sample: x = src * exp(coef[0]); y = mlsadf(x, coef, ...)
 *                coef[k] += slope[k]
 * Frame i is processed only when ``(i + 1) * hop <= n_src``.
 */
int mlsa_synth_batch(const void *src, int src_is_float,
                     const double *b, int n_frames, int order,
                     int hop, double alpha, int pd,
                     double *delay, int transpose,
                     void *out, int out_is_float,
                     int n_src)
{
    const float *srcf;
    const double *srcd;
    float *outf;
    double *outd;
    double *coef;
    double *slope;
    const double *b_prev;
    const double *b_curr;
    int i, j, k, ncoef, written = 0;

    if (src == NULL || b == NULL || delay == NULL || out == NULL)
        return -1;
    if (n_frames <= 0 || order < 0 || hop <= 0 || n_src <= 0)
        return -1;
    if (pd < 4 || pd > 7)
        return -1;

    ncoef = order + 1;
    coef = (double *) malloc((size_t) ncoef * sizeof(double));
    slope = (double *) malloc((size_t) ncoef * sizeof(double));
    if (coef == NULL || slope == NULL) {
        free(coef);
        free(slope);
        return -1;
    }

    srcf = (const float *) src;
    srcd = (const double *) src;
    outf = (float *) out;
    outd = (double *) out;

    for (i = 0; i < n_frames; i++) {
        int start = i * hop;
        int end = (i + 1) * hop;
        int frame_len;

        /* Same break rule as Synthesizer.synthesis. */
        if (end > n_src)
            break;

        frame_len = end - start; /* always == hop */

        b_prev = (i == 0) ? b : b + (size_t) (i - 1) * ncoef;
        b_curr = b + (size_t) i * ncoef;

        for (k = 0; k < ncoef; k++) {
            slope[k] = (b_curr[k] - b_prev[k]) / (double) frame_len;
            coef[k] = b_prev[k];
        }

        for (j = 0; j < frame_len; j++) {
            double x;
            double y;
            int pos = start + j;

            if (src_is_float)
                x = (double) srcf[pos];
            else
                x = srcd[pos];

            /* Excitation gain from the interpolated 0-th coefficient. */
            x *= exp(coef[0]);

            if (transpose)
                y = mlsadft(x, coef, order, alpha, pd, delay);
            else
                y = mlsadf(x, coef, order, alpha, pd, delay);

            if (out_is_float)
                outf[pos] = (float) y;
            else
                outd[pos] = y;

            written++;

            /* Repeated in-place accumulation, matching ``coef += slope``. */
            for (k = 0; k < ncoef; k++)
                coef[k] += slope[k];
        }
    }

    free(coef);
    free(slope);
    return written;
}
