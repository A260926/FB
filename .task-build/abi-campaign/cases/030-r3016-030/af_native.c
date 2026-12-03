/* AUTO-GENERATED native unit for case r3016-030. */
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
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NO P1/S4/L1 %zu\n", (size_t)offsetof(af_t_S4, f_L1));
    fprintf(f, "NO P1/S4/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S4, f_A3[0]));
    fprintf(f, "NO P2/S8/L5 %zu\n", (size_t)offsetof(af_t_S8, f_L5));
    fprintf(f, "NO P2/S8/L6 %zu\n", (size_t)offsetof(af_t_S8, f_L6));
    fprintf(f, "NO P2/S8/L7 %zu\n", (size_t)offsetof(af_t_S8, f_L7));
    fprintf(f, "NO P3/S20/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_S11.f_A10[0]));
    fprintf(f, "NO P3/S20/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_S11.f_A10[1]));
    fprintf(f, "NO P3/S20/S11/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_S11.f_A10[2]));
    fprintf(f, "NO P3/S20/S11/A10[3]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_S11.f_A10[3]));
    fprintf(f, "NO P3/S20/A16[0]/S15/L12 %zu\n", (size_t)offsetof(af_t_S20, f_A16[0].f_L12));
    fprintf(f, "NO P3/S20/A16[0]/S15/L13 %zu\n", (size_t)offsetof(af_t_S20, f_A16[0].f_L13));
    fprintf(f, "NO P3/S20/A16[0]/S15/L14 %zu\n", (size_t)offsetof(af_t_S20, f_A16[0].f_L14));
    fprintf(f, "NO P3/S20/A16[1]/S15/L12 %zu\n", (size_t)offsetof(af_t_S20, f_A16[1].f_L12));
    fprintf(f, "NO P3/S20/A16[1]/S15/L13 %zu\n", (size_t)offsetof(af_t_S20, f_A16[1].f_L13));
    fprintf(f, "NO P3/S20/A16[1]/S15/L14 %zu\n", (size_t)offsetof(af_t_S20, f_A16[1].f_L14));
    fprintf(f, "NO P3/S20/L17 %zu\n", (size_t)offsetof(af_t_S20, f_L17));
    fprintf(f, "NO P3/S20/L18 %zu\n", (size_t)offsetof(af_t_S20, f_L18));
    fprintf(f, "NO P3/S20/L19 %zu\n", (size_t)offsetof(af_t_S20, f_L19));
    fprintf(f, "NO P7/S34/A25[0]/L24 %zu\n", (size_t)offsetof(af_t_S34, f_A25[0]));
    fprintf(f, "NO P7/S34/A31[0]/S30/L26 %zu\n", (size_t)offsetof(af_t_S34, f_A31[0].f_L26));
    fprintf(f, "NO P7/S34/A31[0]/S30/L27 %zu\n", (size_t)offsetof(af_t_S34, f_A31[0].f_L27));
    fprintf(f, "NO P7/S34/A31[0]/S30/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S34, f_A31[0].f_A29[0]));
    fprintf(f, "NO P7/S34/A31[0]/S30/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S34, f_A31[0].f_A29[1]));
    fprintf(f, "NO P7/S34/A31[0]/S30/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S34, f_A31[0].f_A29[2]));
    fprintf(f, "NO P7/S34/A31[0]/S30/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S34, f_A31[0].f_A29[3]));
    fprintf(f, "NO P7/S34/A31[1]/S30/L26 %zu\n", (size_t)offsetof(af_t_S34, f_A31[1].f_L26));
    fprintf(f, "NO P7/S34/A31[1]/S30/L27 %zu\n", (size_t)offsetof(af_t_S34, f_A31[1].f_L27));
    fprintf(f, "NO P7/S34/A31[1]/S30/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S34, f_A31[1].f_A29[0]));
    fprintf(f, "NO P7/S34/A31[1]/S30/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S34, f_A31[1].f_A29[1]));
    fprintf(f, "NO P7/S34/A31[1]/S30/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S34, f_A31[1].f_A29[2]));
    fprintf(f, "NO P7/S34/A31[1]/S30/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S34, f_A31[1].f_A29[3]));
    fprintf(f, "NO P7/S34/L32 %zu\n", (size_t)offsetof(af_t_S34, f_L32));
    fprintf(f, "NO P7/S34/L33 %zu\n", (size_t)offsetof(af_t_S34, f_L33));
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
    af_r = (uint16_t)((p_P3.f_S11.f_A10[3]) + (1));
    return af_r;
}
