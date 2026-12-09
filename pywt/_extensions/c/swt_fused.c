/*
 * Copyright (c) 2026 The PyWavelets Developers
 *
 * Fused SWT kernels (see swt_fused.h).  The indexing conventions here are
 * identical to those of the generic periodization SWT kernels:
 *
 *   forward at level l, f = 2**(l-1), filter length L:
 *     out[o, c] = sum_k h[k] * x[(o + floor(L*f/2) - k*f) mod N, c]
 *
 *   inverse step (canonical synthesis convention matched to the polyphase
 *   implementation in pywt._swt.iswt/iswtn):
 *     X[t, c] = 1/2 * sum_k ( g0[k] * A[(t + (Lr/2 - 1)*f - k*f) mod N, c]
 *                            + g1[k] * D[(t + (Lr/2 - 1)*f - k*f) mod N, c] )
 *
 * The modulo indexing makes the boundary handling exactly the periodic
 * extension used by MODE_PERIODIZATION.
 */

#include "swt_fused.h"

#include <stdlib.h>
#include <string.h>

/* Maximum channels per block in the inverse chain.  A width of 16 keeps the
 * channel loop vectorizable on the target platform; the actual block width
 * is additionally capped at C/4 so the two ping-pong buffers never exceed
 * half the size of one (N, C) signal array.  For the target workload
 * (N ~= 32768, C = 64) the block width is 16 and the workspace is 8 MiB,
 * i.e. exactly 0.5 * signal size. */
#ifndef SWT_FUSED_BLOCK
#define SWT_FUSED_BLOCK 16
#endif

int double_swt_fused_step(const double *const restrict x,
                         double *const restrict cA,
                         double *const restrict cD,
                         size_t N, size_t C,
                         const DiscreteWavelet *const wavelet,
                         unsigned int level) {
    if (x == NULL || cA == NULL || cD == NULL || wavelet == NULL ||
        N == 0 || C == 0 || level < 1) {
        return -1;
    }

    const size_t f = (size_t)1 << (level - 1);
    const size_t L = wavelet->dec_len;
    const size_t half = (L * f) / 2;
    const double *hA = wavelet->dec_lo_double;
    const double *hD = wavelet->dec_hi_double;
    if (L == 0 || hA == NULL || hD == NULL) {
        return -2;
    }

    memset(cA, 0, N * C * sizeof(double));
    memset(cD, 0, N * C * sizeof(double));

    for (size_t o = 0; o < N; ++o) {
        double *restrict dA = cA + o * C;
        double *restrict dD = cD + o * C;
        for (size_t k = 0; k < L; ++k) {
            long idx = (long)o + (long)half - (long)k * (long)f;
            const long mod = (long)N;
            idx %= mod;
            if (idx < 0) {
                idx += mod;
            }
            const double *restrict src = x + (size_t)idx * C;
            const double ha = hA[k];
            const double hd = hD[k];
            for (size_t c = 0; c < C; ++c) {
                dA[c] += ha * src[c];
                dD[c] += hd * src[c];
            }
        }
    }
    return 0;
}

int double_iswt_fused_chain(const double *const cA_n,
                            const double **cD,
                            int nlevels, size_t N, size_t C,
                            const DiscreteWavelet *const wavelet,
                            double *const restrict out) {
    if (cA_n == NULL || cD == NULL || wavelet == NULL || out == NULL ||
        nlevels < 1 || N == 0 || C == 0) {
        return -1;
    }

    const size_t Lr = wavelet->rec_len;
    const double *r0 = wavelet->rec_lo_double;
    const double *r1 = wavelet->rec_hi_double;
    if (Lr == 0 || r0 == NULL || r1 == NULL) {
        return -2;
    }

    /* Block width: keep the ping-pong workspace at or below 0.5 signal
     * (2*N*b*8 <= 0.5*N*C*8  <=>  b <= C/4), but never wider than the
     * vectorization-friendly maximum. */
    size_t block = C / 4;
    if (block < 1) {
        block = 1;
    }
    if (block > SWT_FUSED_BLOCK) {
        block = SWT_FUSED_BLOCK;
    }

    for (size_t c0 = 0; c0 < C; c0 += block) {
        size_t b = C - c0;
        if (b > block) {
            b = block;
        }

        double *cur = (double *)malloc(N * b * sizeof(double));
        double *nxt = (double *)malloc(N * b * sizeof(double));
        if (cur == NULL || nxt == NULL) {
            free(cur);
            free(nxt);
            return -3;
        }

        /* Gather the coarsest approximation block (source is strided over
         * the full channel dimension). */
        for (size_t t = 0; t < N; ++t) {
            const double *src_row = cA_n + t * C + c0;
            double *dst_row = cur + t * b;
            for (size_t j = 0; j < b; ++j) {
                dst_row[j] = src_row[j];
            }
        }

        for (int l = nlevels; l >= 1; --l) {
            const size_t f = (size_t)1 << (l - 1);
            const long shift = (long)(Lr / 2 - 1) * (long)f;
            const double *Dl = cD[l - 1];

            memset(nxt, 0, N * b * sizeof(double));

            for (size_t t = 0; t < N; ++t) {
                double *restrict dst = nxt + t * b;
                for (size_t k = 0; k < Lr; ++k) {
                    long idx = (long)t + shift - (long)k * (long)f;
                    const long mod = (long)N;
                    idx %= mod;
                    if (idx < 0) {
                        idx += mod;
                    }
                    const double *restrict pA = cur + (size_t)idx * b;
                    const double *restrict pD = Dl + (size_t)idx * C + c0;
                    const double g0 = 0.5 * r0[k];
                    const double g1 = 0.5 * r1[k];
                    for (size_t j = 0; j < b; ++j) {
                        dst[j] += g0 * pA[j] + g1 * pD[j];
                    }
                }
            }

            double *tmp = cur;
            cur = nxt;
            nxt = tmp;
        }

        /* Scatter the reconstructed block into the strided output. */
        for (size_t t = 0; t < N; ++t) {
            const double *src_row = cur + t * b;
            double *dst_row = out + t * C + c0;
            for (size_t j = 0; j < b; ++j) {
                dst_row[j] = src_row[j];
            }
        }

        free(cur);
        free(nxt);
    }

    return 0;
}
