/* AUTO-GENERATED native unit for case r3016-032. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S41 %zu %u\n", (size_t)sizeof(af_t_S41), (unsigned)_Alignof(af_t_S41));
    fprintf(f, "NO P2/S4/L2 %zu\n", (size_t)offsetof(af_t_S4, f_L2));
    fprintf(f, "NO P2/S4/L3 %zu\n", (size_t)offsetof(af_t_S4, f_L3));
    fprintf(f, "NO P3/S6/L5 %zu\n", (size_t)offsetof(af_t_S6, f_L5));
    fprintf(f, "NO P4/S8/L7 %zu\n", (size_t)offsetof(af_t_S8, f_L7));
    fprintf(f, "NO P5/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P8/S26/S15/L13 %zu\n", (size_t)offsetof(af_t_S26, f_S15.f_L13));
    fprintf(f, "NO P8/S26/S15/L14 %zu\n", (size_t)offsetof(af_t_S26, f_S15.f_L14));
    fprintf(f, "NO P8/S26/L16 %zu\n", (size_t)offsetof(af_t_S26, f_L16));
    fprintf(f, "NO P8/S26/L17 %zu\n", (size_t)offsetof(af_t_S26, f_L17));
    fprintf(f, "NO P8/S26/S24/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S26, f_S24.f_A19[0]));
    fprintf(f, "NO P8/S26/S24/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S26, f_S24.f_A19[1]));
    fprintf(f, "NO P8/S26/S24/A19[2]/L18 %zu\n", (size_t)offsetof(af_t_S26, f_S24.f_A19[2]));
    fprintf(f, "NO P8/S26/S24/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S26, f_S24.f_A21[0]));
    fprintf(f, "NO P8/S26/S24/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S26, f_S24.f_A21[1]));
    fprintf(f, "NO P8/S26/S24/L22 %zu\n", (size_t)offsetof(af_t_S26, f_S24.f_L22));
    fprintf(f, "NO P8/S26/S24/L23 %zu\n", (size_t)offsetof(af_t_S26, f_S24.f_L23));
    fprintf(f, "NO P8/S26/L25 %zu\n", (size_t)offsetof(af_t_S26, f_L25));
    fprintf(f, "NO P9/S30/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S30, f_A28[0]));
    fprintf(f, "NO P9/S30/L29 %zu\n", (size_t)offsetof(af_t_S30, f_L29));
    fprintf(f, "NO RET/S41/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S41, f_A32[0]));
    fprintf(f, "NO RET/S41/A32[1]/L31 %zu\n", (size_t)offsetof(af_t_S41, f_A32[1]));
    fprintf(f, "NO RET/S41/A32[2]/L31 %zu\n", (size_t)offsetof(af_t_S41, f_A32[2]));
    fprintf(f, "NO RET/S41/A32[3]/L31 %zu\n", (size_t)offsetof(af_t_S41, f_A32[3]));
    fprintf(f, "NO RET/S41/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S41, f_A34[0]));
    fprintf(f, "NO RET/S41/A34[1]/L33 %zu\n", (size_t)offsetof(af_t_S41, f_A34[1]));
    fprintf(f, "NO RET/S41/L35 %zu\n", (size_t)offsetof(af_t_S41, f_L35));
    fprintf(f, "NO RET/S41/L36 %zu\n", (size_t)offsetof(af_t_S41, f_L36));
    fprintf(f, "NO RET/S41/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S41, f_A38[0]));
    fprintf(f, "NO RET/S41/A38[1]/L37 %zu\n", (size_t)offsetof(af_t_S41, f_A38[1]));
    fprintf(f, "NO RET/S41/A38[2]/L37 %zu\n", (size_t)offsetof(af_t_S41, f_A38[2]));
    fprintf(f, "NO RET/S41/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S41, f_A40[0]));
    fprintf(f, "NO RET/S41/A40[1]/L39 %zu\n", (size_t)offsetof(af_t_S41, f_A40[1]));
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
    af_r.f_A32[0] = (uint64_t)((p_P8.f_S15.f_L14) + (3));
    af_r.f_A32[1] = (uint64_t)(p_P2.f_L3);
    af_r.f_A32[2] = (uint64_t)((p_P8.f_S24.f_L22) + (p_P0));
    af_r.f_A32[3] = (uint64_t)(p_P2.f_L3);
    af_r.f_A34[0] = (double)((p_P8.f_S24.f_A19[2]) + (1));
    af_r.f_A34[1] = (double)((p_P8.f_L16) + (1));
    af_r.f_L35 = (uint64_t)((p_P8.f_S15.f_L14) + (1));
    af_r.f_L36 = (double)((p_P8.f_S24.f_A19[2]) + (p_P9.f_L29));
    af_r.f_A38[0] = (float)((p_P3.f_L5) + (p_P7));
    af_r.f_A38[1] = (float)((p_P9.f_A28[0]) + (p_P7));
    af_r.f_A38[2] = (float)((p_P6) + (p_P8.f_S15.f_L14));
    af_r.f_A40[0] = (int32_t)((p_P2.f_L3) + (p_P8.f_S24.f_A19[1]));
    af_r.f_A40[1] = (int32_t)(p_P6);
    return af_r;
}
