/* AUTO-GENERATED native unit for case r3016-023. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S3 %zu %u\n", (size_t)sizeof(af_t_S3), (unsigned)_Alignof(af_t_S3));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NO P0/S8/L0 %zu\n", (size_t)offsetof(af_t_S8, f_L0));
    fprintf(f, "NO P0/S8/L1 %zu\n", (size_t)offsetof(af_t_S8, f_L1));
    fprintf(f, "NO P0/S8/S5/S3/L2 %zu\n", (size_t)offsetof(af_t_S8, f_S5.f_S3.f_L2));
    fprintf(f, "NO P0/S8/S5/L4 %zu\n", (size_t)offsetof(af_t_S8, f_S5.f_L4));
    fprintf(f, "NO P0/S8/L6 %zu\n", (size_t)offsetof(af_t_S8, f_L6));
    fprintf(f, "NO P0/S8/L7 %zu\n", (size_t)offsetof(af_t_S8, f_L7));
    fprintf(f, "NO P1/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0]));
    fprintf(f, "NO P1/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1]));
    fprintf(f, "NO P1/S11/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[2]));
    fprintf(f, "NO P1/S11/A10[3]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[3]));
    fprintf(f, "NO P2/S13/L12 %zu\n", (size_t)offsetof(af_t_S13, f_L12));
    fprintf(f, "NO P3/S21/A18[0]/S17/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A18[0].f_A15[0]));
    fprintf(f, "NO P3/S21/A18[0]/S17/L16 %zu\n", (size_t)offsetof(af_t_S21, f_A18[0].f_L16));
    fprintf(f, "NO P3/S21/A18[1]/S17/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A18[1].f_A15[0]));
    fprintf(f, "NO P3/S21/A18[1]/S17/L16 %zu\n", (size_t)offsetof(af_t_S21, f_A18[1].f_L16));
    fprintf(f, "NO P3/S21/A18[2]/S17/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A18[2].f_A15[0]));
    fprintf(f, "NO P3/S21/A18[2]/S17/L16 %zu\n", (size_t)offsetof(af_t_S21, f_A18[2].f_L16));
    fprintf(f, "NO P3/S21/A18[3]/S17/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A18[3].f_A15[0]));
    fprintf(f, "NO P3/S21/A18[3]/S17/L16 %zu\n", (size_t)offsetof(af_t_S21, f_A18[3].f_L16));
    fprintf(f, "NO P3/S21/L19 %zu\n", (size_t)offsetof(af_t_S21, f_L19));
    fprintf(f, "NO P3/S21/L20 %zu\n", (size_t)offsetof(af_t_S21, f_L20));
    fprintf(f, "NO RET/S34/L28 %zu\n", (size_t)offsetof(af_t_S34, f_L28));
    fprintf(f, "NO RET/S34/S31/L29 %zu\n", (size_t)offsetof(af_t_S34, f_S31.f_L29));
    fprintf(f, "NO RET/S34/S31/L30 %zu\n", (size_t)offsetof(af_t_S34, f_S31.f_L30));
    fprintf(f, "NO RET/S34/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S34, f_A33[0]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;
af_arg_P6_t af_obs_P6;
af_arg_P7_t af_obs_P7;
af_arg_P8_t af_obs_P8;
af_arg_P9_t af_obs_P9;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_obs_P7 = p_P7;
    af_obs_P8 = p_P8;
    af_obs_P9 = p_P9;
    af_R_t af_r;
    af_r.f_L28 = (int32_t)((p_P3.f_A18[2].f_L16) + (3));
    af_r.f_S31.f_L29 = (uint16_t)((p_P1.f_A10[2]) + (1));
    af_r.f_S31.f_L30 = (uint16_t)((p_P3.f_A18[1].f_A15[0]) + (p_P0.f_L0));
    af_r.f_A33[0] = (int8_t)((p_P9) + (2));
    return af_r;
}
