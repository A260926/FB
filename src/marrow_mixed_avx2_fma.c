/* AVX2+FMA instantiation of the mixed-skeleton tile kernel (8-wide). Selected only when the
 * dispatch carries MRW_FEAT_FMA; here mrw_w_fma lowers to _mm256_fmadd_ps. */
#define MRW_ISA_AVX2 1
#define MRW_ISA_FMA  1
#define MRW_MIXED_KERNEL mrw_mixed_kernel_avx2_fma
#include "marrow_mixed_simd.h"
