/* AUTO-GENERATED native unit for case r2026-015. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S1 %zu %u\n", (size_t)sizeof(af_t_S1), (unsigned)_Alignof(af_t_S1));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "NO P3/S10/S8/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S10, f_S8.f_A5[0]));
    fprintf(f, "NO P3/S10/S8/L6 %zu\n", (size_t)offsetof(af_t_S10, f_S8.f_L6));
    fprintf(f, "NO P3/S10/S8/L7 %zu\n", (size_t)offsetof(af_t_S10, f_S8.f_L7));
    fprintf(f, "NO P3/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P5/S13/L12 %zu\n", (size_t)offsetof(af_t_S13, f_L12));
    fprintf(f, "NO RET/S25/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S25, f_A16[0]));
    fprintf(f, "NO RET/S25/A16[1]/L15 %zu\n", (size_t)offsetof(af_t_S25, f_A16[1]));
    fprintf(f, "NO RET/S25/L17 %zu\n", (size_t)offsetof(af_t_S25, f_L17));
    fprintf(f, "NO RET/S25/S20/L18 %zu\n", (size_t)offsetof(af_t_S25, f_S20.f_L18));
    fprintf(f, "NO RET/S25/S20/L19 %zu\n", (size_t)offsetof(af_t_S25, f_S20.f_L19));
    fprintf(f, "NO RET/S25/L21 %zu\n", (size_t)offsetof(af_t_S25, f_L21));
    fprintf(f, "NO RET/S25/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S25, f_A23[0]));
    fprintf(f, "NO RET/S25/L24 %zu\n", (size_t)offsetof(af_t_S25, f_L24));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;
af_arg_P6_t af_obs_P6;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_R_t af_r;
    af_r.f_A16[0] = (int8_t)(p_P3.f_S8.f_L6);
    af_r.f_A16[1] = (int8_t)((p_P0.f_L0) + (p_P5.f_L12));
    af_r.f_L17 = (int8_t)(p_P5.f_L12);
    af_r.f_S20.f_L18 = (int32_t)(p_P3.f_S8.f_L6);
    af_r.f_S20.f_L19 = (int32_t)((p_P1) + (p_P4));
    af_r.f_L21 = (float)((p_P5.f_L12) + (p_P3.f_S8.f_L7));
    af_r.f_A23[0] = (int8_t)(p_P3.f_S8.f_L7);
    af_r.f_L24 = (uint16_t)(p_P3.f_S8.f_A5[0]);
    return af_r;
}
