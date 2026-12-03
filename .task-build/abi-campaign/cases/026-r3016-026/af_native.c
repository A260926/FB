/* AUTO-GENERATED native unit for case r3016-026. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NO P0/S5/L0 %zu\n", (size_t)offsetof(af_t_S5, f_L0));
    fprintf(f, "NO P0/S5/L1 %zu\n", (size_t)offsetof(af_t_S5, f_L1));
    fprintf(f, "NO P0/S5/L2 %zu\n", (size_t)offsetof(af_t_S5, f_L2));
    fprintf(f, "NO P0/S5/L3 %zu\n", (size_t)offsetof(af_t_S5, f_L3));
    fprintf(f, "NO P0/S5/L4 %zu\n", (size_t)offsetof(af_t_S5, f_L4));
    fprintf(f, "NO P2/S15/S12/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S15, f_S12.f_A8[0]));
    fprintf(f, "NO P2/S15/S12/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S15, f_S12.f_A8[1]));
    fprintf(f, "NO P2/S15/S12/A8[2]/L7 %zu\n", (size_t)offsetof(af_t_S15, f_S12.f_A8[2]));
    fprintf(f, "NO P2/S15/S12/A8[3]/L7 %zu\n", (size_t)offsetof(af_t_S15, f_S12.f_A8[3]));
    fprintf(f, "NO P2/S15/S12/L9 %zu\n", (size_t)offsetof(af_t_S15, f_S12.f_L9));
    fprintf(f, "NO P2/S15/S12/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_S12.f_A11[0]));
    fprintf(f, "NO P2/S15/S12/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_S12.f_A11[1]));
    fprintf(f, "NO P2/S15/S12/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_S12.f_A11[2]));
    fprintf(f, "NO P2/S15/L13 %zu\n", (size_t)offsetof(af_t_S15, f_L13));
    fprintf(f, "NO P2/S15/L14 %zu\n", (size_t)offsetof(af_t_S15, f_L14));
    fprintf(f, "NO P6/S26/L19 %zu\n", (size_t)offsetof(af_t_S26, f_L19));
    fprintf(f, "NO P6/S26/S23/L20 %zu\n", (size_t)offsetof(af_t_S26, f_S23.f_L20));
    fprintf(f, "NO P6/S26/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S26, f_S23.f_A22[0]));
    fprintf(f, "NO P6/S26/A25[0]/L24 %zu\n", (size_t)offsetof(af_t_S26, f_A25[0]));
    fprintf(f, "NO P7/S28/L27 %zu\n", (size_t)offsetof(af_t_S28, f_L27));
    fprintf(f, "NO RET/S39/L29 %zu\n", (size_t)offsetof(af_t_S39, f_L29));
    fprintf(f, "NO RET/S39/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S39, f_A31[0]));
    fprintf(f, "NO RET/S39/S34/L32 %zu\n", (size_t)offsetof(af_t_S39, f_S34.f_L32));
    fprintf(f, "NO RET/S39/S34/L33 %zu\n", (size_t)offsetof(af_t_S39, f_S34.f_L33));
    fprintf(f, "NO RET/S39/L35 %zu\n", (size_t)offsetof(af_t_S39, f_L35));
    fprintf(f, "NO RET/S39/L36 %zu\n", (size_t)offsetof(af_t_S39, f_L36));
    fprintf(f, "NO RET/S39/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S39, f_A38[0]));
    fprintf(f, "NO RET/S39/A38[1]/L37 %zu\n", (size_t)offsetof(af_t_S39, f_A38[1]));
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
    af_r.f_L29 = (float)((p_P2.f_S12.f_A11[1]) + (p_P2.f_S12.f_A8[0]));
    af_r.f_A31[0] = (float)(p_P1);
    af_r.f_S34.f_L32 = (int8_t)(p_P0.f_L3);
    af_r.f_S34.f_L33 = (float)((p_P7.f_L27) + (p_P2.f_L13));
    af_r.f_L35 = (uint16_t)(p_P2.f_S12.f_A8[3]);
    af_r.f_L36 = (int32_t)((p_P0.f_L2) + (p_P2.f_S12.f_A8[3]));
    af_r.f_A38[0] = (int32_t)(p_P0.f_L0);
    af_r.f_A38[1] = (int32_t)(p_P6.f_S23.f_A22[0]);
    return af_r;
}
