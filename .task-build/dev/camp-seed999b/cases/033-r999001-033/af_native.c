/* AUTO-GENERATED native unit for case r999001-033. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NO RET/S6/L2 %zu\n", (size_t)offsetof(af_t_S6, f_L2));
    fprintf(f, "NO RET/S6/L3 %zu\n", (size_t)offsetof(af_t_S6, f_L3));
    fprintf(f, "NO RET/S6/L4 %zu\n", (size_t)offsetof(af_t_S6, f_L4));
    fprintf(f, "NO RET/S6/L5 %zu\n", (size_t)offsetof(af_t_S6, f_L5));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_L2 = (int32_t)(p_P1);
    af_r.f_L3 = (float)((p_P1) + (2));
    af_r.f_L4 = (float)(p_P1);
    af_r.f_L5 = (int32_t)((p_P0) + (p_P1));
    return af_r;
}
