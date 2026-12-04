/* AVX2 (no-FMA) instantiation of the mixed-skeleton tile kernel (8-wide). Selected when the
 * host has AVX2 but not FMA (or a canonical AVX2 dispatch without the FMA bit). Built with
 * -mavx2 -mf16c -mno-fma -ffp-contract=off so mrw_w_fma lowers to separate mul+add. */
#define MRW_ISA_AVX2 1
#define MRW_MIXED_KERNEL mrw_mixed_kernel_avx2
#include "marrow_mixed_simd.h"
