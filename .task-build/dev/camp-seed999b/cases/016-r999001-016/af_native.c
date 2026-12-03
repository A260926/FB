/* AUTO-GENERATED native unit for case r999001-016. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S2 %zu %u\n", (size_t)sizeof(af_t_S2), (unsigned)_Alignof(af_t_S2));
    fprintf(f, "NL S9 %zu %u\n", (size_t)sizeof(af_t_S9), (unsigned)_Alignof(af_t_S9));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NO P0/S11/L0 %zu\n", (size_t)offsetof(af_t_S11, f_L0));
    fprintf(f, "NO P0/S11/S2/L1 %zu\n", (size_t)offsetof(af_t_S11, f_S2.f_L1));
    fprintf(f, "NO P0/S11/A10[0]/S9/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A4[0]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A4[1]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A4[2]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A4[3]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A4[3]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A6[0]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A6[1]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A6[2]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A8[0]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A8[1]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A4[0]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A4[1]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A4[2]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A4[3]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A4[3]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A6[0]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A6[1]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A6[2]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A8[0]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A8[1]));
    fprintf(f, "NO P4/S18/L15 %zu\n", (size_t)offsetof(af_t_S18, f_L15));
    fprintf(f, "NO P4/S18/L16 %zu\n", (size_t)offsetof(af_t_S18, f_L16));
    fprintf(f, "NO P4/S18/L17 %zu\n", (size_t)offsetof(af_t_S18, f_L17));
    fprintf(f, "NO P6/S22/L20 %zu\n", (size_t)offsetof(af_t_S22, f_L20));
    fprintf(f, "NO P6/S22/L21 %zu\n", (size_t)offsetof(af_t_S22, f_L21));
    fprintf(f, "NO RET/S35/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S35, f_A26[0]));
    fprintf(f, "NO RET/S35/A26[1]/L25 %zu\n", (size_t)offsetof(af_t_S35, f_A26[1]));
    fprintf(f, "NO RET/S35/A26[2]/L25 %zu\n", (size_t)offsetof(af_t_S35, f_A26[2]));
    fprintf(f, "NO RET/S35/A26[3]/L25 %zu\n", (size_t)offsetof(af_t_S35, f_A26[3]));
    fprintf(f, "NO RET/S35/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S35, f_A28[0]));
    fprintf(f, "NO RET/S35/A28[1]/L27 %zu\n", (size_t)offsetof(af_t_S35, f_A28[1]));
    fprintf(f, "NO RET/S35/L29 %zu\n", (size_t)offsetof(af_t_S35, f_L29));
    fprintf(f, "NO RET/S35/L30 %zu\n", (size_t)offsetof(af_t_S35, f_L30));
    fprintf(f, "NO RET/S35/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S35, f_A32[0]));
    fprintf(f, "NO RET/S35/A32[1]/L31 %zu\n", (size_t)offsetof(af_t_S35, f_A32[1]));
    fprintf(f, "NO RET/S35/A32[2]/L31 %zu\n", (size_t)offsetof(af_t_S35, f_A32[2]));
    fprintf(f, "NO RET/S35/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[0]));
    fprintf(f, "NO RET/S35/A34[1]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[1]));
    fprintf(f, "NO RET/S35/A34[2]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[2]));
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

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_obs_P7 = p_P7;
    af_obs_P8 = p_P8;
    af_R_t af_r;
    af_r.f_A26[0] = (uint64_t)((p_P0.f_A10[1].f_A4[0]) + (p_P0.f_A10[0].f_A4[1]));
    af_r.f_A26[1] = (uint64_t)((p_P0.f_A10[0].f_A4[3]) + (p_P0.f_A10[0].f_A8[1]));
    af_r.f_A26[2] = (uint64_t)((p_P0.f_A10[1].f_A4[0]) + (p_P0.f_A10[1].f_A6[1]));
    af_r.f_A26[3] = (uint64_t)((p_P8) + (2));
    af_r.f_A28[0] = (double)((p_P1) + (1));
    af_r.f_A28[1] = (double)((p_P0.f_A10[1].f_A4[0]) + (3));
    af_r.f_L29 = (uint64_t)((p_P3) + (p_P0.f_A10[0].f_A4[2]));
    af_r.f_L30 = (double)(p_P5);
    af_r.f_A32[0] = (float)(p_P0.f_A10[0].f_A8[1]);
    af_r.f_A32[1] = (float)(p_P0.f_A10[1].f_A6[0]);
    af_r.f_A32[2] = (float)(p_P0.f_A10[0].f_A6[1]);
    af_r.f_A34[0] = (int32_t)((p_P0.f_A10[0].f_A6[1]) + (p_P0.f_A10[0].f_A4[0]));
    af_r.f_A34[1] = (int32_t)(p_P6.f_L20);
    af_r.f_A34[2] = (int32_t)((p_P7) + (p_P0.f_A10[0].f_A4[0]));
    return af_r;
}
