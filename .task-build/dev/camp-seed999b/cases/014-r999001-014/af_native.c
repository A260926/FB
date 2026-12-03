/* AUTO-GENERATED native unit for case r999001-014. */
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
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S29 %zu %u\n", (size_t)sizeof(af_t_S29), (unsigned)_Alignof(af_t_S29));
    fprintf(f, "NO P1/S9/S8/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S9, f_S8.f_A2[0]));
    fprintf(f, "NO P1/S9/S8/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S9, f_S8.f_A2[1]));
    fprintf(f, "NO P1/S9/S8/S4/L3 %zu\n", (size_t)offsetof(af_t_S9, f_S8.f_S4.f_L3));
    fprintf(f, "NO P1/S9/S8/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S9, f_S8.f_A6[0]));
    fprintf(f, "NO P1/S9/S8/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S9, f_S8.f_A6[1]));
    fprintf(f, "NO P1/S9/S8/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S9, f_S8.f_A6[2]));
    fprintf(f, "NO P1/S9/S8/A6[3]/L5 %zu\n", (size_t)offsetof(af_t_S9, f_S8.f_A6[3]));
    fprintf(f, "NO P1/S9/S8/L7 %zu\n", (size_t)offsetof(af_t_S9, f_S8.f_L7));
    fprintf(f, "NO P3/S23/L11 %zu\n", (size_t)offsetof(af_t_S23, f_L11));
    fprintf(f, "NO P3/S23/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S23, f_A13[0]));
    fprintf(f, "NO P3/S23/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S23, f_A13[1]));
    fprintf(f, "NO P3/S23/A13[2]/L12 %zu\n", (size_t)offsetof(af_t_S23, f_A13[2]));
    fprintf(f, "NO P3/S23/L14 %zu\n", (size_t)offsetof(af_t_S23, f_L14));
    fprintf(f, "NO P3/S23/A22[0]/S21/L15 %zu\n", (size_t)offsetof(af_t_S23, f_A22[0].f_L15));
    fprintf(f, "NO P3/S23/A22[0]/S21/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S23, f_A22[0].f_A17[0]));
    fprintf(f, "NO P3/S23/A22[0]/S21/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S23, f_A22[0].f_A19[0]));
    fprintf(f, "NO P3/S23/A22[0]/S21/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S23, f_A22[0].f_A19[1]));
    fprintf(f, "NO P3/S23/A22[0]/S21/L20 %zu\n", (size_t)offsetof(af_t_S23, f_A22[0].f_L20));
    fprintf(f, "NO P3/S23/A22[1]/S21/L15 %zu\n", (size_t)offsetof(af_t_S23, f_A22[1].f_L15));
    fprintf(f, "NO P3/S23/A22[1]/S21/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S23, f_A22[1].f_A17[0]));
    fprintf(f, "NO P3/S23/A22[1]/S21/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S23, f_A22[1].f_A19[0]));
    fprintf(f, "NO P3/S23/A22[1]/S21/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S23, f_A22[1].f_A19[1]));
    fprintf(f, "NO P3/S23/A22[1]/S21/L20 %zu\n", (size_t)offsetof(af_t_S23, f_A22[1].f_L20));
    fprintf(f, "NO RET/S30/L26 %zu\n", (size_t)offsetof(af_t_S30, f_L26));
    fprintf(f, "NO RET/S30/S29/L27 %zu\n", (size_t)offsetof(af_t_S30, f_S29.f_L27));
    fprintf(f, "NO RET/S30/S29/L28 %zu\n", (size_t)offsetof(af_t_S30, f_S29.f_L28));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_R_t af_r;
    af_r.f_L26 = (int8_t)((p_P3.f_A13[1]) + (2));
    af_r.f_S29.f_L27 = (uint16_t)((p_P3.f_A22[0].f_L15) + (1));
    af_r.f_S29.f_L28 = (int32_t)(p_P1.f_S8.f_L7);
    return af_r;
}
