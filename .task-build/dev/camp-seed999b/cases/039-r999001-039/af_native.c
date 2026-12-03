/* AUTO-GENERATED native unit for case r999001-039. */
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
    fprintf(f, "NO P0/S3/L0 %zu\n", (size_t)offsetof(af_t_S3, f_L0));
    fprintf(f, "NO P0/S3/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S3, f_A2[0]));
    fprintf(f, "NO P0/S3/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S3, f_A2[1]));
    fprintf(f, "NO P0/S3/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S3, f_A2[2]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r = (double)((p_P0.f_A2[2]) + (p_P0.f_L0));
    return af_r;
}
