/* AUTO-GENERATED native unit for case r999001-017. */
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
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S44 %zu %u\n", (size_t)sizeof(af_t_S44), (unsigned)_Alignof(af_t_S44));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NO P0/S2/L0 %zu\n", (size_t)offsetof(af_t_S2, f_L0));
    fprintf(f, "NO P0/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO P1/S5/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S5, f_A4[0]));
    fprintf(f, "NO P1/S5/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S5, f_A4[1]));
    fprintf(f, "NO P3/S10/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S10, f_A8[0]));
    fprintf(f, "NO P3/S10/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S10, f_A8[1]));
    fprintf(f, "NO P3/S10/A8[2]/L7 %zu\n", (size_t)offsetof(af_t_S10, f_A8[2]));
    fprintf(f, "NO P3/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P5/S16/S15/L12 %zu\n", (size_t)offsetof(af_t_S16, f_S15.f_L12));
    fprintf(f, "NO P5/S16/S15/L13 %zu\n", (size_t)offsetof(af_t_S16, f_S15.f_L13));
    fprintf(f, "NO P5/S16/S15/L14 %zu\n", (size_t)offsetof(af_t_S16, f_S15.f_L14));
    fprintf(f, "NO P6/S30/L17 %zu\n", (size_t)offsetof(af_t_S30, f_L17));
    fprintf(f, "NO P6/S30/S26/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S30, f_S26.f_A19[0]));
    fprintf(f, "NO P6/S30/S26/S21/L20 %zu\n", (size_t)offsetof(af_t_S30, f_S26.f_S21.f_L20));
    fprintf(f, "NO P6/S30/S26/S24/L22 %zu\n", (size_t)offsetof(af_t_S30, f_S26.f_S24.f_L22));
    fprintf(f, "NO P6/S30/S26/S24/L23 %zu\n", (size_t)offsetof(af_t_S30, f_S26.f_S24.f_L23));
    fprintf(f, "NO P6/S30/S26/L25 %zu\n", (size_t)offsetof(af_t_S30, f_S26.f_L25));
    fprintf(f, "NO P6/S30/L27 %zu\n", (size_t)offsetof(af_t_S30, f_L27));
    fprintf(f, "NO P6/S30/L28 %zu\n", (size_t)offsetof(af_t_S30, f_L28));
    fprintf(f, "NO P6/S30/L29 %zu\n", (size_t)offsetof(af_t_S30, f_L29));
    fprintf(f, "NO P7/S34/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S34, f_A32[0]));
    fprintf(f, "NO P7/S34/A32[1]/L31 %zu\n", (size_t)offsetof(af_t_S34, f_A32[1]));
    fprintf(f, "NO P7/S34/A32[2]/L31 %zu\n", (size_t)offsetof(af_t_S34, f_A32[2]));
    fprintf(f, "NO P7/S34/L33 %zu\n", (size_t)offsetof(af_t_S34, f_L33));
    fprintf(f, "NO RET/S44/L36 %zu\n", (size_t)offsetof(af_t_S44, f_L36));
    fprintf(f, "NO RET/S44/S39/L37 %zu\n", (size_t)offsetof(af_t_S44, f_S39.f_L37));
    fprintf(f, "NO RET/S44/S39/L38 %zu\n", (size_t)offsetof(af_t_S44, f_S39.f_L38));
    fprintf(f, "NO RET/S44/A41[0]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_A41[0]));
    fprintf(f, "NO RET/S44/A41[1]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_A41[1]));
    fprintf(f, "NO RET/S44/A41[2]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_A41[2]));
    fprintf(f, "NO RET/S44/A43[0]/L42 %zu\n", (size_t)offsetof(af_t_S44, f_A43[0]));
    fprintf(f, "NO RET/S44/A43[1]/L42 %zu\n", (size_t)offsetof(af_t_S44, f_A43[1]));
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
    af_r.f_L36 = (uint16_t)((p_P6.f_L29) + (1));
    af_r.f_S39.f_L37 = (int8_t)(p_P3.f_L9);
    af_r.f_S39.f_L38 = (int32_t)((p_P6.f_S26.f_S24.f_L22) + (1));
    af_r.f_A41[0] = (int8_t)(p_P7.f_L33);
    af_r.f_A41[1] = (int8_t)(p_P6.f_L29);
    af_r.f_A41[2] = (int8_t)(p_P7.f_A32[1]);
    af_r.f_A43[0] = (uint16_t)(p_P6.f_L29);
    af_r.f_A43[1] = (uint16_t)((p_P1.f_A4[1]) + (p_P3.f_A8[0]));
    return af_r;
}
