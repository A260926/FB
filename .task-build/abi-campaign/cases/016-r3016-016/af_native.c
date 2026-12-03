/* AUTO-GENERATED native unit for case r3016-016. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S9 %zu %u\n", (size_t)sizeof(af_t_S9), (unsigned)_Alignof(af_t_S9));
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NO P0/S9/L0 %zu\n", (size_t)offsetof(af_t_S9, f_L0));
    fprintf(f, "NO P0/S9/S6/L1 %zu\n", (size_t)offsetof(af_t_S9, f_S6.f_L1));
    fprintf(f, "NO P0/S9/S6/L2 %zu\n", (size_t)offsetof(af_t_S9, f_S6.f_L2));
    fprintf(f, "NO P0/S9/S6/L3 %zu\n", (size_t)offsetof(af_t_S9, f_S6.f_L3));
    fprintf(f, "NO P0/S9/S6/L4 %zu\n", (size_t)offsetof(af_t_S9, f_S6.f_L4));
    fprintf(f, "NO P0/S9/S6/L5 %zu\n", (size_t)offsetof(af_t_S9, f_S6.f_L5));
    fprintf(f, "NO P0/S9/L7 %zu\n", (size_t)offsetof(af_t_S9, f_L7));
    fprintf(f, "NO P0/S9/L8 %zu\n", (size_t)offsetof(af_t_S9, f_L8));
    fprintf(f, "NO RET/S15/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_A11[0]));
    fprintf(f, "NO RET/S15/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_A11[1]));
    fprintf(f, "NO RET/S15/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_A11[2]));
    fprintf(f, "NO RET/S15/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S15, f_A13[0]));
    fprintf(f, "NO RET/S15/L14 %zu\n", (size_t)offsetof(af_t_S15, f_L14));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;

af_R_t af_native_fn(af_arg_P0_t p_P0) {
    af_obs_P0 = p_P0;
    af_R_t af_r;
    af_r.f_A11[0] = (int32_t)(p_P0.f_S6.f_L4);
    af_r.f_A11[1] = (int32_t)((p_P0.f_S6.f_L1) + (1));
    af_r.f_A11[2] = (int32_t)(p_P0.f_L0);
    af_r.f_A13[0] = (int8_t)(p_P0.f_L7);
    af_r.f_L14 = (float)((p_P0.f_L7) + (p_P0.f_L0));
    return af_r;
}
