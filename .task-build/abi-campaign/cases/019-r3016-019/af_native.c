/* AUTO-GENERATED native unit for case r3016-019. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NO P0/S6/L0 %zu\n", (size_t)offsetof(af_t_S6, f_L0));
    fprintf(f, "NO P0/S6/L1 %zu\n", (size_t)offsetof(af_t_S6, f_L1));
    fprintf(f, "NO P0/S6/L2 %zu\n", (size_t)offsetof(af_t_S6, f_L2));
    fprintf(f, "NO P0/S6/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S6, f_A4[0]));
    fprintf(f, "NO P0/S6/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S6, f_A4[1]));
    fprintf(f, "NO P0/S6/L5 %zu\n", (size_t)offsetof(af_t_S6, f_L5));
    fprintf(f, "NO P2/S10/L8 %zu\n", (size_t)offsetof(af_t_S10, f_L8));
    fprintf(f, "NO P2/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P4/S16/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S16, f_A13[0]));
    fprintf(f, "NO P4/S16/L14 %zu\n", (size_t)offsetof(af_t_S16, f_L14));
    fprintf(f, "NO P4/S16/L15 %zu\n", (size_t)offsetof(af_t_S16, f_L15));
    fprintf(f, "NO P5/S25/L17 %zu\n", (size_t)offsetof(af_t_S25, f_L17));
    fprintf(f, "NO P5/S25/A21[0]/S20/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[0].f_A19[0]));
    fprintf(f, "NO P5/S25/A21[0]/S20/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[0].f_A19[1]));
    fprintf(f, "NO P5/S25/A21[0]/S20/A19[2]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[0].f_A19[2]));
    fprintf(f, "NO P5/S25/A21[1]/S20/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[1].f_A19[0]));
    fprintf(f, "NO P5/S25/A21[1]/S20/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[1].f_A19[1]));
    fprintf(f, "NO P5/S25/A21[1]/S20/A19[2]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[1].f_A19[2]));
    fprintf(f, "NO P5/S25/A21[2]/S20/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[2].f_A19[0]));
    fprintf(f, "NO P5/S25/A21[2]/S20/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[2].f_A19[1]));
    fprintf(f, "NO P5/S25/A21[2]/S20/A19[2]/L18 %zu\n", (size_t)offsetof(af_t_S25, f_A21[2].f_A19[2]));
    fprintf(f, "NO P5/S25/L22 %zu\n", (size_t)offsetof(af_t_S25, f_L22));
    fprintf(f, "NO P5/S25/L23 %zu\n", (size_t)offsetof(af_t_S25, f_L23));
    fprintf(f, "NO P5/S25/L24 %zu\n", (size_t)offsetof(af_t_S25, f_L24));
    fprintf(f, "NO P8/S35/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S35, f_A29[0]));
    fprintf(f, "NO P8/S35/L30 %zu\n", (size_t)offsetof(af_t_S35, f_L30));
    fprintf(f, "NO P8/S35/L31 %zu\n", (size_t)offsetof(af_t_S35, f_L31));
    fprintf(f, "NO P8/S35/L32 %zu\n", (size_t)offsetof(af_t_S35, f_L32));
    fprintf(f, "NO P8/S35/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[0]));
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
    af_r = (float)(p_P0.f_A4[0]);
    return af_r;
}
