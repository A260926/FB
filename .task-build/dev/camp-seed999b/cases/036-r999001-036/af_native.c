/* AUTO-GENERATED native unit for case r999001-036. */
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
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S49 %zu %u\n", (size_t)sizeof(af_t_S49), (unsigned)_Alignof(af_t_S49));
    fprintf(f, "NO P2/S5/L2 %zu\n", (size_t)offsetof(af_t_S5, f_L2));
    fprintf(f, "NO P2/S5/L3 %zu\n", (size_t)offsetof(af_t_S5, f_L3));
    fprintf(f, "NO P2/S5/L4 %zu\n", (size_t)offsetof(af_t_S5, f_L4));
    fprintf(f, "NO P4/S23/L7 %zu\n", (size_t)offsetof(af_t_S23, f_L7));
    fprintf(f, "NO P4/S23/S12/L8 %zu\n", (size_t)offsetof(af_t_S23, f_S12.f_L8));
    fprintf(f, "NO P4/S23/S12/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S23, f_S12.f_A10[0]));
    fprintf(f, "NO P4/S23/S12/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S23, f_S12.f_A10[1]));
    fprintf(f, "NO P4/S23/S12/L11 %zu\n", (size_t)offsetof(af_t_S23, f_S12.f_L11));
    fprintf(f, "NO P4/S23/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S23, f_A14[0]));
    fprintf(f, "NO P4/S23/S22/L15 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_L15));
    fprintf(f, "NO P4/S23/S22/L16 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_L16));
    fprintf(f, "NO P4/S23/S22/L17 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_L17));
    fprintf(f, "NO P4/S23/S22/S20/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S20.f_A19[0]));
    fprintf(f, "NO P4/S23/S22/L21 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_L21));
    fprintf(f, "NO P5/S30/A27[0]/S26/A25[0]/L24 %zu\n", (size_t)offsetof(af_t_S30, f_A27[0].f_A25[0]));
    fprintf(f, "NO P5/S30/A27[0]/S26/A25[1]/L24 %zu\n", (size_t)offsetof(af_t_S30, f_A27[0].f_A25[1]));
    fprintf(f, "NO P5/S30/A27[0]/S26/A25[2]/L24 %zu\n", (size_t)offsetof(af_t_S30, f_A27[0].f_A25[2]));
    fprintf(f, "NO P5/S30/A27[0]/S26/A25[3]/L24 %zu\n", (size_t)offsetof(af_t_S30, f_A27[0].f_A25[3]));
    fprintf(f, "NO P5/S30/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[0]));
    fprintf(f, "NO P5/S30/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[1]));
    fprintf(f, "NO P5/S30/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[2]));
    fprintf(f, "NO P8/S36/L33 %zu\n", (size_t)offsetof(af_t_S36, f_L33));
    fprintf(f, "NO P8/S36/L34 %zu\n", (size_t)offsetof(af_t_S36, f_L34));
    fprintf(f, "NO P8/S36/L35 %zu\n", (size_t)offsetof(af_t_S36, f_L35));
    fprintf(f, "NO RET/S49/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S49, f_A40[0]));
    fprintf(f, "NO RET/S49/A40[1]/L39 %zu\n", (size_t)offsetof(af_t_S49, f_A40[1]));
    fprintf(f, "NO RET/S49/A40[2]/L39 %zu\n", (size_t)offsetof(af_t_S49, f_A40[2]));
    fprintf(f, "NO RET/S49/A40[3]/L39 %zu\n", (size_t)offsetof(af_t_S49, f_A40[3]));
    fprintf(f, "NO RET/S49/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S49, f_A42[0]));
    fprintf(f, "NO RET/S49/A42[1]/L41 %zu\n", (size_t)offsetof(af_t_S49, f_A42[1]));
    fprintf(f, "NO RET/S49/A42[2]/L41 %zu\n", (size_t)offsetof(af_t_S49, f_A42[2]));
    fprintf(f, "NO RET/S49/L43 %zu\n", (size_t)offsetof(af_t_S49, f_L43));
    fprintf(f, "NO RET/S49/L44 %zu\n", (size_t)offsetof(af_t_S49, f_L44));
    fprintf(f, "NO RET/S49/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S49, f_A46[0]));
    fprintf(f, "NO RET/S49/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S49, f_A46[1]));
    fprintf(f, "NO RET/S49/A48[0]/L47 %zu\n", (size_t)offsetof(af_t_S49, f_A48[0]));
    fprintf(f, "NO RET/S49/A48[1]/L47 %zu\n", (size_t)offsetof(af_t_S49, f_A48[1]));
    fprintf(f, "NO RET/S49/A48[2]/L47 %zu\n", (size_t)offsetof(af_t_S49, f_A48[2]));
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
    af_r.f_A40[0] = (uint64_t)((p_P4.f_S12.f_L8) + (2));
    af_r.f_A40[1] = (uint64_t)((p_P5.f_A29[0]) + (1));
    af_r.f_A40[2] = (uint64_t)((p_P9) + (p_P5.f_A29[1]));
    af_r.f_A40[3] = (uint64_t)(p_P5.f_A27[0].f_A25[3]);
    af_r.f_A42[0] = (double)((p_P7) + (p_P4.f_S12.f_L8));
    af_r.f_A42[1] = (double)((p_P4.f_S22.f_L16) + (p_P5.f_A27[0].f_A25[3]));
    af_r.f_A42[2] = (double)((p_P7) + (p_P5.f_A27[0].f_A25[2]));
    af_r.f_L43 = (uint64_t)((p_P10) + (p_P5.f_A27[0].f_A25[3]));
    af_r.f_L44 = (double)((p_P10) + (p_P5.f_A29[0]));
    af_r.f_A46[0] = (float)((p_P7) + (3));
    af_r.f_A46[1] = (float)(p_P2.f_L4);
    af_r.f_A48[0] = (int32_t)((p_P4.f_S22.f_L17) + (2));
    af_r.f_A48[1] = (int32_t)((p_P4.f_S12.f_L11) + (2));
    af_r.f_A48[2] = (int32_t)((p_P0) + (p_P5.f_A27[0].f_A25[2]));
    return af_r;
}
