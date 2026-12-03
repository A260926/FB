/* AUTO-GENERATED native unit for case r12345-021. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S37 %zu %u\n", (size_t)sizeof(af_t_S37), (unsigned)_Alignof(af_t_S37));
    fprintf(f, "NO P0/S13/S7/L0 %zu\n", (size_t)offsetof(af_t_S13, f_S7.f_L0));
    fprintf(f, "NO P0/S13/S7/L1 %zu\n", (size_t)offsetof(af_t_S13, f_S7.f_L1));
    fprintf(f, "NO P0/S13/S7/S5/L2 %zu\n", (size_t)offsetof(af_t_S13, f_S7.f_S5.f_L2));
    fprintf(f, "NO P0/S13/S7/S5/L3 %zu\n", (size_t)offsetof(af_t_S13, f_S7.f_S5.f_L3));
    fprintf(f, "NO P0/S13/S7/S5/L4 %zu\n", (size_t)offsetof(af_t_S13, f_S7.f_S5.f_L4));
    fprintf(f, "NO P0/S13/S7/L6 %zu\n", (size_t)offsetof(af_t_S13, f_S7.f_L6));
    fprintf(f, "NO P0/S13/L8 %zu\n", (size_t)offsetof(af_t_S13, f_L8));
    fprintf(f, "NO P0/S13/S11/L9 %zu\n", (size_t)offsetof(af_t_S13, f_S11.f_L9));
    fprintf(f, "NO P0/S13/S11/L10 %zu\n", (size_t)offsetof(af_t_S13, f_S11.f_L10));
    fprintf(f, "NO P0/S13/L12 %zu\n", (size_t)offsetof(af_t_S13, f_L12));
    fprintf(f, "NO P3/S24/S21/L16 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_L16));
    fprintf(f, "NO P3/S24/S21/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A18[0]));
    fprintf(f, "NO P3/S24/S21/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A18[1]));
    fprintf(f, "NO P3/S24/S21/A18[2]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A18[2]));
    fprintf(f, "NO P3/S24/S21/L19 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_L19));
    fprintf(f, "NO P3/S24/S21/L20 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_L20));
    fprintf(f, "NO P3/S24/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0]));
    fprintf(f, "NO P3/S24/A23[1]/L22 %zu\n", (size_t)offsetof(af_t_S24, f_A23[1]));
    fprintf(f, "NO P9/S37/L30 %zu\n", (size_t)offsetof(af_t_S37, f_L30));
    fprintf(f, "NO P9/S37/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S37, f_A32[0]));
    fprintf(f, "NO P9/S37/A32[1]/L31 %zu\n", (size_t)offsetof(af_t_S37, f_A32[1]));
    fprintf(f, "NO P9/S37/A32[2]/L31 %zu\n", (size_t)offsetof(af_t_S37, f_A32[2]));
    fprintf(f, "NO P9/S37/A32[3]/L31 %zu\n", (size_t)offsetof(af_t_S37, f_A32[3]));
    fprintf(f, "NO P9/S37/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S37, f_A34[0]));
    fprintf(f, "NO P9/S37/A34[1]/L33 %zu\n", (size_t)offsetof(af_t_S37, f_A34[1]));
    fprintf(f, "NO P9/S37/A34[2]/L33 %zu\n", (size_t)offsetof(af_t_S37, f_A34[2]));
    fprintf(f, "NO P9/S37/A34[3]/L33 %zu\n", (size_t)offsetof(af_t_S37, f_A34[3]));
    fprintf(f, "NO P9/S37/L35 %zu\n", (size_t)offsetof(af_t_S37, f_L35));
    fprintf(f, "NO P9/S37/L36 %zu\n", (size_t)offsetof(af_t_S37, f_L36));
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
af_arg_P10_t af_obs_P10;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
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
    af_obs_P10 = p_P10;
    af_R_t af_r;
    af_r = (uint64_t)(p_P9.f_A34[0]);
    return af_r;
}
