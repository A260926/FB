/* AVX2 (no-FMA) instantiation of the mixed-batch kernel (8-wide). Selected when the host has AVX2
 * but not FMA; built so it emits no FMA. */
#define MRW_ISA_AVX2 1
#define MRW_MIXED_KERNEL mrw_mixed_kernel_avx2
#include "marrow_mixed_simd.h"
