/*
 * Pure-C core of the fast MLSA vocoder path.
 *
 * Nothing in this file depends on Python, which allows the same code to be
 * unit-tested against the reference SPTK C implementations.
 *
 * The filter arithmetic is a line-by-line transcription of
 * lib/SPTK/bin/mlsadf/_mlsadf.c; mc2b transcribes
 * lib/SPTK/bin/mc2b/_mc2b.c and the excitation block transcribes
 * lib/SPTK/bin/excite/_excite.c (with mseq()/nrandom() taken verbatim from
 * the SPTK sources compiled alongside this file).
 */
#ifndef PYSPTK_MLSA_CORE_H
#define PYSPTK_MLSA_CORE_H

#include <stddef.h>

/* Return 1 for pade orders supported by SPTK (4, 5, 6, 7), else 0. */
int mlf_valid_pade(int pd);

/* Required length of the MLSA delay buffer: 3*(pd+1) + pd*(order+2). */
ptrdiff_t mlf_mlsadf_delay_length(int order, int pd);

/*
 * Filter one frame of ``flen`` samples, interpolating the filter
 * coefficients sample-by-sample between prev_b and curr_b, exactly as
 * Synthesizer.synthesis_one_frame does:
 *
 *     slope = (curr_b - prev_b) / flen
 *     coef  = prev_b; coef += slope after every sample
 *     y[i]  = filter(source[i] * exp(coef[0]), coef)
 *
 * ``delay`` holds the persistent filter state (updated in place);
 * ``coef`` and ``slope`` are caller-provided scratch arrays of
 * (order + 1) doubles each.  ``transpose`` selects mlsadft when non-zero.
 */
void mlf_mlsadf_frame(double *y, const double *source, int flen,
                      const double *prev_b, const double *curr_b,
                      int order, double alpha, int pd, double *delay,
                      int transpose, double *coef, double *slope);

/*
 * Filter a whole utterance in one native call.  ``b`` is a C-contiguous
 * (nframes x (order + 1)) matrix and ``y`` a buffer of ``nsamp`` doubles;
 * samples not covered by any frame are written as zero, matching the
 * zero-initialized output of the reference Synthesizer.
 */
void mlf_mlsadf_utterance(double *y, const double *source, ptrdiff_t nsamp,
                          const double *b, ptrdiff_t nframes,
                          ptrdiff_t width, int hopsize, double alpha,
                          int pd, double *delay, int transpose);

/*
 * In-place mel-cepstrum -> MLSA coefficient conversion of ``n_vec``
 * contiguous vectors, each of length ``inner``:
 *
 *     b[m] = mc[m]; b[k] = mc[k] - alpha * b[k + 1]
 */
void mlf_mc2b_inplace(double *base, ptrdiff_t inner, ptrdiff_t n_vec,
                      double alpha);

/*
 * Excitation generation, identical to SPTK excite().  ``out`` must hold
 * fprd * (n - 1) doubles.
 */
void mlf_excite_block(const double *pitch, int n, double *out, int fprd,
                      int iprd, int gauss, int seed);

#endif /* PYSPTK_MLSA_CORE_H */
