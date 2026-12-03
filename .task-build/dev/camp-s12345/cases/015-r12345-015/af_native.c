/* AUTO-GENERATED native unit for case r12345-015. */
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
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "NO P1/S11/L2 %zu\n", (size_t)offsetof(af_t_S11, f_L2));
    fprintf(f, "NO P1/S11/L3 %zu\n", (size_t)offsetof(af_t_S11, f_L3));
    fprintf(f, "NO P1/S11/S10/L4 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L4));
    fprintf(f, "NO P1/S11/S10/L5 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L5));
    fprintf(f, "NO P1/S11/S10/L6 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L6));
    fprintf(f, "NO P1/S11/S10/L7 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L7));
    fprintf(f, "NO P1/S11/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[0]));
    fprintf(f, "NO P1/S11/S10/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[1]));
    fprintf(f, "NO P4/S16/L14 %zu\n", (size_t)offsetof(af_t_S16, f_L14));
    fprintf(f, "NO P4/S16/L15 %zu\n", (size_t)offsetof(af_t_S16, f_L15));
    fprintf(f, "NO P6/S19/L18 %zu\n", (size_t)offsetof(af_t_S19, f_L18));
    fprintf(f, "NO P7/S22/L20 %zu\n", (size_t)offsetof(af_t_S22, f_L20));
    fprintf(f, "NO P7/S22/L21 %zu\n", (size_t)offsetof(af_t_S22, f_L21));
    fprintf(f, "NO P9/S26/L24 %zu\n", (size_t)offsetof(af_t_S26, f_L24));
    fprintf(f, "NO P9/S26/L25 %zu\n", (size_t)offsetof(af_t_S26, f_L25));
    fprintf(f, "NO RET/S38/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S38, f_A29[0]));
    fprintf(f, "NO RET/S38/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S38, f_A29[1]));
    fprintf(f, "NO RET/S38/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S38, f_A29[2]));
    fprintf(f, "NO RET/S38/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S38, f_A31[0]));
    fprintf(f, "NO RET/S38/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S38, f_A31[1]));
    fprintf(f, "NO RET/S38/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S38, f_A31[2]));
    fprintf(f, "NO RET/S38/L32 %zu\n", (size_t)offsetof(af_t_S38, f_L32));
    fprintf(f, "NO RET/S38/L33 %zu\n", (size_t)offsetof(af_t_S38, f_L33));
    fprintf(f, "NO RET/S38/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S38, f_A35[0]));
    fprintf(f, "NO RET/S38/A35[1]/L34 %zu\n", (size_t)offsetof(af_t_S38, f_A35[1]));
    fprintf(f, "NO RET/S38/A35[2]/L34 %zu\n", (size_t)offsetof(af_t_S38, f_A35[2]));
    fprintf(f, "NO RET/S38/A35[3]/L34 %zu\n", (size_t)offsetof(af_t_S38, f_A35[3]));
    fprintf(f, "NO RET/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S38, f_A37[0]));
    fprintf(f, "NO RET/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S38, f_A37[1]));
    fprintf(f, "NO RET/S38/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S38, f_A37[2]));
    fprintf(f, "NO RET/S38/A37[3]/L36 %zu\n", (size_t)offsetof(af_t_S38, f_A37[3]));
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
    af_r.f_A29[0] = (uint64_t)(p_P1.f_L2);
    af_r.f_A29[1] = (uint64_t)((p_P5) + (1));
    af_r.f_A29[2] = (uint64_t)((p_P1.f_S10.f_A9[1]) + (3));
    af_r.f_A31[0] = (double)(p_P10);
    af_r.f_A31[1] = (double)(p_P4.f_L15);
    af_r.f_A31[2] = (double)(p_P10);
    af_r.f_L32 = (uint64_t)((p_P10) + (p_P3));
    af_r.f_L33 = (double)((p_P7.f_L21) + (1));
    af_r.f_A35[0] = (float)((p_P10) + (p_P1.f_S10.f_A9[0]));
    af_r.f_A35[1] = (float)(p_P7.f_L20);
    af_r.f_A35[2] = (float)(p_P3);
    af_r.f_A35[3] = (float)((p_P4.f_L14) + (p_P1.f_S10.f_L5));
    af_r.f_A37[0] = (int32_t)((p_P1.f_S10.f_L6) + (p_P1.f_S10.f_L7));
    af_r.f_A37[1] = (int32_t)(p_P4.f_L15);
    af_r.f_A37[2] = (int32_t)(p_P1.f_L3);
    af_r.f_A37[3] = (int32_t)((p_P1.f_S10.f_L4) + (p_P1.f_S10.f_A9[0]));
    return af_r;
}
