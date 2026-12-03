/* AUTO-GENERATED native unit for case r999001-038. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S2 %zu %u\n", (size_t)sizeof(af_t_S2), (unsigned)_Alignof(af_t_S2));
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NO P0/S2/L0 %zu\n", (size_t)offsetof(af_t_S2, f_L0));
    fprintf(f, "NO P0/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO P1/S7/L3 %zu\n", (size_t)offsetof(af_t_S7, f_L3));
    fprintf(f, "NO P1/S7/L4 %zu\n", (size_t)offsetof(af_t_S7, f_L4));
    fprintf(f, "NO P1/S7/L5 %zu\n", (size_t)offsetof(af_t_S7, f_L5));
    fprintf(f, "NO P1/S7/L6 %zu\n", (size_t)offsetof(af_t_S7, f_L6));
    fprintf(f, "NO RET/S15/L10 %zu\n", (size_t)offsetof(af_t_S15, f_L10));
    fprintf(f, "NO RET/S15/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S15, f_A12[0]));
    fprintf(f, "NO RET/S15/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S15, f_A14[0]));
    fprintf(f, "NO RET/S15/A14[1]/L13 %zu\n", (size_t)offsetof(af_t_S15, f_A14[1]));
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
    af_r.f_L10 = (int32_t)((p_P1.f_L4) + (2));
    af_r.f_A12[0] = (uint16_t)(p_P1.f_L3);
    af_r.f_A14[0] = (uint16_t)((p_P1.f_L4) + (3));
    af_r.f_A14[1] = (uint16_t)((p_P1.f_L6) + (p_P3));
    return af_r;
}
