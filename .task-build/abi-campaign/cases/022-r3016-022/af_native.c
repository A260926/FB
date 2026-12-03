/* AUTO-GENERATED native unit for case r3016-022. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NO P0/S7/L0 %zu\n", (size_t)offsetof(af_t_S7, f_L0));
    fprintf(f, "NO P0/S7/L1 %zu\n", (size_t)offsetof(af_t_S7, f_L1));
    fprintf(f, "NO P0/S7/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S7, f_A3[0]));
    fprintf(f, "NO P0/S7/A3[1]/L2 %zu\n", (size_t)offsetof(af_t_S7, f_A3[1]));
    fprintf(f, "NO P0/S7/A3[2]/L2 %zu\n", (size_t)offsetof(af_t_S7, f_A3[2]));
    fprintf(f, "NO P0/S7/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S7, f_A5[0]));
    fprintf(f, "NO P0/S7/L6 %zu\n", (size_t)offsetof(af_t_S7, f_L6));
    fprintf(f, "NO P1/S10/L8 %zu\n", (size_t)offsetof(af_t_S10, f_L8));
    fprintf(f, "NO P1/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P7/S17/L16 %zu\n", (size_t)offsetof(af_t_S17, f_L16));
    fprintf(f, "NO P8/S23/L18 %zu\n", (size_t)offsetof(af_t_S23, f_L18));
    fprintf(f, "NO P8/S23/L19 %zu\n", (size_t)offsetof(af_t_S23, f_L19));
    fprintf(f, "NO P8/S23/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S23, f_A21[0]));
    fprintf(f, "NO P8/S23/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S23, f_A21[1]));
    fprintf(f, "NO P8/S23/A21[2]/L20 %zu\n", (size_t)offsetof(af_t_S23, f_A21[2]));
    fprintf(f, "NO P8/S23/A21[3]/L20 %zu\n", (size_t)offsetof(af_t_S23, f_A21[3]));
    fprintf(f, "NO P8/S23/L22 %zu\n", (size_t)offsetof(af_t_S23, f_L22));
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
    af_r = (float)(p_P8.f_L18);
    return af_r;
}
