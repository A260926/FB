/* AUTO-GENERATED native unit for case r999001-019. */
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
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NO P0/S2/L0 %zu\n", (size_t)offsetof(af_t_S2, f_L0));
    fprintf(f, "NO P0/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO P2/S8/L4 %zu\n", (size_t)offsetof(af_t_S8, f_L4));
    fprintf(f, "NO P2/S8/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S8, f_A6[0]));
    fprintf(f, "NO P2/S8/L7 %zu\n", (size_t)offsetof(af_t_S8, f_L7));
    fprintf(f, "NO P3/S14/L9 %zu\n", (size_t)offsetof(af_t_S14, f_L9));
    fprintf(f, "NO P3/S14/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S14, f_A11[0]));
    fprintf(f, "NO P3/S14/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S14, f_A11[1]));
    fprintf(f, "NO P3/S14/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S14, f_A11[2]));
    fprintf(f, "NO P3/S14/L12 %zu\n", (size_t)offsetof(af_t_S14, f_L12));
    fprintf(f, "NO P3/S14/L13 %zu\n", (size_t)offsetof(af_t_S14, f_L13));
    fprintf(f, "NO RET/S23/S21/L19 %zu\n", (size_t)offsetof(af_t_S23, f_S21.f_L19));
    fprintf(f, "NO RET/S23/S21/L20 %zu\n", (size_t)offsetof(af_t_S23, f_S21.f_L20));
    fprintf(f, "NO RET/S23/L22 %zu\n", (size_t)offsetof(af_t_S23, f_L22));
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

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_obs_P7 = p_P7;
    af_R_t af_r;
    af_r.f_S21.f_L19 = (float)((p_P7) + (2));
    af_r.f_S21.f_L20 = (uint16_t)(p_P2.f_L7);
    af_r.f_L22 = (int32_t)(p_P2.f_L4);
    return af_r;
}
