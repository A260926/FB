/*
 * Fused, memory-bounded SWT hot kernels used by the Python-level fast path
 * in pywt._swt.
 *
 * These implement the same circular a-trous convolutions as the generic
 * kernels in wt.template.c / convolution.template.c, but evaluate both bands
 * together over the channel dimension with a simple contiguous loop so the
 * compiler can vectorize it.  The inverse chain processes channel blocks, so
 * its only temporary workspace is two buffers of N*block_channels doubles
 * (block_channels == SWT_FUSED_BLOCK).
 *
 * Only the float64 path is provided; all other dtypes and layouts continue to
 * use the original Cython/C implementation.
 */
#pragma once

#include <stddef.h>

#include "wavelets.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One fused SWT decomposition step at absolute decomposition `level`
 * (1-based; the filter is dilated by 2**(level-1)).  `x`, `cA` and `cD`
 * are C-contiguous arrays of shape (N, C) with the transform along axis 0
 * (the long time axis).  Both output arrays are fully written. */
int double_swt_fused_step(const double *const restrict x,
                          double *const restrict cA,
                          double *const restrict cD,
                          size_t N, size_t C,
                          const DiscreteWavelet *const wavelet,
                          unsigned int level);

/* Full multilevel SWT inverse for one (N, C) C-contiguous problem.
 * `cA_n` is the coarsest approximation (level n) and `cD[l-1]` is the
 * detail coefficient at level l (l runs n..1); `cD` is an array of n
 * pointers to the detail arrays.  `out` (N*C) receives the reconstructed
 * signal.  Channel blocking keeps peak temporary memory small.
 * Returns 0 on success, negative on invalid arguments / allocation failure. */
int double_iswt_fused_chain(const double *const cA_n,
                            const double **cD,
                            int nlevels, size_t N, size_t C,
                            const DiscreteWavelet *const wavelet,
                            double *const restrict out);

#ifdef __cplusplus
}
#endif
