/* AUTO-GENERATED native unit for case r999001-023. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S27 %zu %u\n", (size_t)sizeof(af_t_S27), (unsigned)_Alignof(af_t_S27));
    fprintf(f, "NO P4/S23/S11/L4 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_L4));
    fprintf(f, "NO P4/S23/S11/L5 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_L5));
    fprintf(f, "NO P4/S23/S11/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_A7[0]));
    fprintf(f, "NO P4/S23/S11/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_A7[1]));
    fprintf(f, "NO P4/S23/S11/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_A7[2]));
    fprintf(f, "NO P4/S23/S11/A7[3]/L6 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_A7[3]));
    fprintf(f, "NO P4/S23/S11/L8 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_L8));
    fprintf(f, "NO P4/S23/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_A10[0]));
    fprintf(f, "NO P4/S23/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_A10[1]));
    fprintf(f, "NO P4/S23/S11/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_A10[2]));
    fprintf(f, "NO P4/S23/S11/A10[3]/L9 %zu\n", (size_t)offsetof(af_t_S23, f_S11.f_A10[3]));
    fprintf(f, "NO P4/S23/S19/L12 %zu\n", (size_t)offsetof(af_t_S23, f_S19.f_L12));
    fprintf(f, "NO P4/S23/S19/S15/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S23, f_S19.f_S15.f_A14[0]));
    fprintf(f, "NO P4/S23/S19/S15/A14[1]/L13 %zu\n", (size_t)offsetof(af_t_S23, f_S19.f_S15.f_A14[1]));
    fprintf(f, "NO P4/S23/S19/S15/A14[2]/L13 %zu\n", (size_t)offsetof(af_t_S23, f_S19.f_S15.f_A14[2]));
    fprintf(f, "NO P4/S23/S19/S15/A14[3]/L13 %zu\n", (size_t)offsetof(af_t_S23, f_S19.f_S15.f_A14[3]));
    fprintf(f, "NO P4/S23/S19/S18/L16 %zu\n", (size_t)offsetof(af_t_S23, f_S19.f_S18.f_L16));
    fprintf(f, "NO P4/S23/S19/S18/L17 %zu\n", (size_t)offsetof(af_t_S23, f_S19.f_S18.f_L17));
    fprintf(f, "NO P4/S23/L20 %zu\n", (size_t)offsetof(af_t_S23, f_L20));
    fprintf(f, "NO P4/S23/L21 %zu\n", (size_t)offsetof(af_t_S23, f_L21));
    fprintf(f, "NO P4/S23/L22 %zu\n", (size_t)offsetof(af_t_S23, f_L22));
    fprintf(f, "NO P5/S27/L24 %zu\n", (size_t)offsetof(af_t_S27, f_L24));
    fprintf(f, "NO P5/S27/L25 %zu\n", (size_t)offsetof(af_t_S27, f_L25));
    fprintf(f, "NO P5/S27/L26 %zu\n", (size_t)offsetof(af_t_S27, f_L26));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;
af_arg_P6_t af_obs_P6;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_R_t af_r;
    af_r = (uint16_t)(p_P5.f_L26);
    return af_r;
}
