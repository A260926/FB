/* AUTO-GENERATED native unit for case r3016-020. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NO RET/S16/S7/L5 %zu\n", (size_t)offsetof(af_t_S16, f_S7.f_L5));
    fprintf(f, "NO RET/S16/S7/L6 %zu\n", (size_t)offsetof(af_t_S16, f_S7.f_L6));
    fprintf(f, "NO RET/S16/L8 %zu\n", (size_t)offsetof(af_t_S16, f_L8));
    fprintf(f, "NO RET/S16/L9 %zu\n", (size_t)offsetof(af_t_S16, f_L9));
    fprintf(f, "NO RET/S16/S12/L10 %zu\n", (size_t)offsetof(af_t_S16, f_S12.f_L10));
    fprintf(f, "NO RET/S16/S12/L11 %zu\n", (size_t)offsetof(af_t_S16, f_S12.f_L11));
    fprintf(f, "NO RET/S16/S15/L13 %zu\n", (size_t)offsetof(af_t_S16, f_S15.f_L13));
    fprintf(f, "NO RET/S16/S15/L14 %zu\n", (size_t)offsetof(af_t_S16, f_S15.f_L14));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_R_t af_r;
    af_r.f_S7.f_L5 = (uint16_t)(p_P3);
    af_r.f_S7.f_L6 = (float)(p_P3);
    af_r.f_L8 = (float)(p_P4);
    af_r.f_L9 = (int32_t)((p_P3) + (p_P2));
    af_r.f_S12.f_L10 = (float)((p_P1) + (p_P2));
    af_r.f_S12.f_L11 = (int8_t)((p_P4) + (2));
    af_r.f_S15.f_L13 = (int8_t)((p_P4) + (p_P3));
    af_r.f_S15.f_L14 = (int32_t)((p_P1) + (p_P2));
    return af_r;
}
