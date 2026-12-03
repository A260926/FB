/* AUTO-GENERATED native unit for case r2026-010. */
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
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S32 %zu %u\n", (size_t)sizeof(af_t_S32), (unsigned)_Alignof(af_t_S32));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S41 %zu %u\n", (size_t)sizeof(af_t_S41), (unsigned)_Alignof(af_t_S41));
    fprintf(f, "NO P0/S6/L0 %zu\n", (size_t)offsetof(af_t_S6, f_L0));
    fprintf(f, "NO P0/S6/L1 %zu\n", (size_t)offsetof(af_t_S6, f_L1));
    fprintf(f, "NO P0/S6/L2 %zu\n", (size_t)offsetof(af_t_S6, f_L2));
    fprintf(f, "NO P0/S6/S4/L3 %zu\n", (size_t)offsetof(af_t_S6, f_S4.f_L3));
    fprintf(f, "NO P0/S6/L5 %zu\n", (size_t)offsetof(af_t_S6, f_L5));
    fprintf(f, "NO P1/S11/L7 %zu\n", (size_t)offsetof(af_t_S11, f_L7));
    fprintf(f, "NO P1/S11/L8 %zu\n", (size_t)offsetof(af_t_S11, f_L8));
    fprintf(f, "NO P1/S11/L9 %zu\n", (size_t)offsetof(af_t_S11, f_L9));
    fprintf(f, "NO P1/S11/L10 %zu\n", (size_t)offsetof(af_t_S11, f_L10));
    fprintf(f, "NO P2/S13/L12 %zu\n", (size_t)offsetof(af_t_S13, f_L12));
    fprintf(f, "NO P5/S33/L16 %zu\n", (size_t)offsetof(af_t_S33, f_L16));
    fprintf(f, "NO P5/S33/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S33, f_A18[0]));
    fprintf(f, "NO P5/S33/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S33, f_A18[1]));
    fprintf(f, "NO P5/S33/A18[2]/L17 %zu\n", (size_t)offsetof(af_t_S33, f_A18[2]));
    fprintf(f, "NO P5/S33/A18[3]/L17 %zu\n", (size_t)offsetof(af_t_S33, f_A18[3]));
    fprintf(f, "NO P5/S33/S25/L19 %zu\n", (size_t)offsetof(af_t_S33, f_S25.f_L19));
    fprintf(f, "NO P5/S33/S25/S21/L20 %zu\n", (size_t)offsetof(af_t_S33, f_S25.f_S21.f_L20));
    fprintf(f, "NO P5/S33/S25/L22 %zu\n", (size_t)offsetof(af_t_S33, f_S25.f_L22));
    fprintf(f, "NO P5/S33/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_S25.f_A24[0]));
    fprintf(f, "NO P5/S33/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S33, f_A27[0]));
    fprintf(f, "NO P5/S33/S32/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_A29[0]));
    fprintf(f, "NO P5/S33/S32/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_A29[1]));
    fprintf(f, "NO P5/S33/S32/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_A29[2]));
    fprintf(f, "NO P5/S33/S32/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_A29[3]));
    fprintf(f, "NO P5/S33/S32/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_A31[0]));
    fprintf(f, "NO P5/S33/S32/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_A31[1]));
    fprintf(f, "NO P6/S36/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[0]));
    fprintf(f, "NO P6/S36/A35[1]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[1]));
    fprintf(f, "NO RET/S41/L37 %zu\n", (size_t)offsetof(af_t_S41, f_L37));
    fprintf(f, "NO RET/S41/L38 %zu\n", (size_t)offsetof(af_t_S41, f_L38));
    fprintf(f, "NO RET/S41/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S41, f_A40[0]));
    fprintf(f, "NO RET/S41/A40[1]/L39 %zu\n", (size_t)offsetof(af_t_S41, f_A40[1]));
    fprintf(f, "NO RET/S41/A40[2]/L39 %zu\n", (size_t)offsetof(af_t_S41, f_A40[2]));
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
    af_r.f_L37 = (int32_t)(p_P5.f_A18[1]);
    af_r.f_L38 = (float)((p_P5.f_S25.f_S21.f_L20) + (2));
    af_r.f_A40[0] = (int32_t)((p_P0.f_L1) + (p_P5.f_S32.f_A29[1]));
    af_r.f_A40[1] = (int32_t)(p_P5.f_S32.f_A31[0]);
    af_r.f_A40[2] = (int32_t)((p_P0.f_L2) + (p_P5.f_L16));
    return af_r;
}
