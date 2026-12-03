/* AUTO-GENERATED native unit for case r12345-019. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S3 %zu %u\n", (size_t)sizeof(af_t_S3), (unsigned)_Alignof(af_t_S3));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NO P2/S3/L2 %zu\n", (size_t)offsetof(af_t_S3, f_L2));
    fprintf(f, "NO P3/S11/L4 %zu\n", (size_t)offsetof(af_t_S11, f_L4));
    fprintf(f, "NO P3/S11/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A6[0]));
    fprintf(f, "NO P3/S11/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A6[1]));
    fprintf(f, "NO P3/S11/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A6[2]));
    fprintf(f, "NO P3/S11/A6[3]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A6[3]));
    fprintf(f, "NO P3/S11/L7 %zu\n", (size_t)offsetof(af_t_S11, f_L7));
    fprintf(f, "NO P3/S11/L8 %zu\n", (size_t)offsetof(af_t_S11, f_L8));
    fprintf(f, "NO P3/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0]));
    fprintf(f, "NO P3/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1]));
    fprintf(f, "NO P3/S11/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[2]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_R_t af_r;
    af_r = (uint64_t)(p_P3.f_A10[1]);
    return af_r;
}
