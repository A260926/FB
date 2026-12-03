/* AUTO-GENERATED native unit for case r3016-011. */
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
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S37 %zu %u\n", (size_t)sizeof(af_t_S37), (unsigned)_Alignof(af_t_S37));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S48 %zu %u\n", (size_t)sizeof(af_t_S48), (unsigned)_Alignof(af_t_S48));
    fprintf(f, "NO P0/S5/L0 %zu\n", (size_t)offsetof(af_t_S5, f_L0));
    fprintf(f, "NO P0/S5/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S5, f_A2[0]));
    fprintf(f, "NO P0/S5/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S5, f_A2[1]));
    fprintf(f, "NO P0/S5/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S5, f_A2[2]));
    fprintf(f, "NO P0/S5/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S5, f_A4[0]));
    fprintf(f, "NO P0/S5/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S5, f_A4[1]));
    fprintf(f, "NO P0/S5/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S5, f_A4[2]));
    fprintf(f, "NO P0/S5/A4[3]/L3 %zu\n", (size_t)offsetof(af_t_S5, f_A4[3]));
    fprintf(f, "NO P3/S10/L8 %zu\n", (size_t)offsetof(af_t_S10, f_L8));
    fprintf(f, "NO P3/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P4/S15/L11 %zu\n", (size_t)offsetof(af_t_S15, f_L11));
    fprintf(f, "NO P4/S15/L12 %zu\n", (size_t)offsetof(af_t_S15, f_L12));
    fprintf(f, "NO P4/S15/L13 %zu\n", (size_t)offsetof(af_t_S15, f_L13));
    fprintf(f, "NO P4/S15/L14 %zu\n", (size_t)offsetof(af_t_S15, f_L14));
    fprintf(f, "NO P5/S20/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S20, f_A17[0]));
    fprintf(f, "NO P5/S20/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S20, f_A17[1]));
    fprintf(f, "NO P5/S20/L18 %zu\n", (size_t)offsetof(af_t_S20, f_L18));
    fprintf(f, "NO P5/S20/L19 %zu\n", (size_t)offsetof(af_t_S20, f_L19));
    fprintf(f, "NO P9/S38/L24 %zu\n", (size_t)offsetof(af_t_S38, f_L24));
    fprintf(f, "NO P9/S38/L25 %zu\n", (size_t)offsetof(af_t_S38, f_L25));
    fprintf(f, "NO P9/S38/L26 %zu\n", (size_t)offsetof(af_t_S38, f_L26));
    fprintf(f, "NO P9/S38/S37/S36/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_A28[0]));
    fprintf(f, "NO P9/S38/S37/S36/A28[1]/L27 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_A28[1]));
    fprintf(f, "NO P9/S38/S37/S36/A28[2]/L27 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_A28[2]));
    fprintf(f, "NO P9/S38/S37/S36/A28[3]/L27 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_A28[3]));
    fprintf(f, "NO P9/S38/S37/S36/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_A30[0]));
    fprintf(f, "NO P9/S38/S37/S36/L31 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_L31));
    fprintf(f, "NO P9/S38/S37/S36/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_A33[0]));
    fprintf(f, "NO P9/S38/S37/S36/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_A35[0]));
    fprintf(f, "NO P9/S38/S37/S36/A35[1]/L34 %zu\n", (size_t)offsetof(af_t_S38, f_S37.f_S36.f_A35[1]));
    fprintf(f, "NO P11/S48/L40 %zu\n", (size_t)offsetof(af_t_S48, f_L40));
    fprintf(f, "NO P11/S48/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S48, f_A42[0]));
    fprintf(f, "NO P11/S48/A44[0]/L43 %zu\n", (size_t)offsetof(af_t_S48, f_A44[0]));
    fprintf(f, "NO P11/S48/A44[1]/L43 %zu\n", (size_t)offsetof(af_t_S48, f_A44[1]));
    fprintf(f, "NO P11/S48/A44[2]/L43 %zu\n", (size_t)offsetof(af_t_S48, f_A44[2]));
    fprintf(f, "NO P11/S48/A44[3]/L43 %zu\n", (size_t)offsetof(af_t_S48, f_A44[3]));
    fprintf(f, "NO P11/S48/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S48, f_A46[0]));
    fprintf(f, "NO P11/S48/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S48, f_A46[1]));
    fprintf(f, "NO P11/S48/A46[2]/L45 %zu\n", (size_t)offsetof(af_t_S48, f_A46[2]));
    fprintf(f, "NO P11/S48/L47 %zu\n", (size_t)offsetof(af_t_S48, f_L47));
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
af_arg_P11_t af_obs_P11;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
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
    af_obs_P11 = p_P11;
    af_R_t af_r;
    af_r = (int8_t)((p_P0.f_A2[0]) + (p_P0.f_A4[3]));
    return af_r;
}
