/* SSE2 instantiation of the mixed-batch kernel (4-wide; two subgroups per 8-lane tile). Its own
 * translation unit so the baseline can never emit AVX. */
#define MRW_ISA_SSE2 1
#define MRW_MIXED_KERNEL mrw_mixed_kernel_sse2
#include "marrow_mixed_simd.h"
