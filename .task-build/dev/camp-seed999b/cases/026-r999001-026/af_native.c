/* AUTO-GENERATED native unit for case r999001-026. */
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
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S49 %zu %u\n", (size_t)sizeof(af_t_S49), (unsigned)_Alignof(af_t_S49));
    fprintf(f, "NL S47 %zu %u\n", (size_t)sizeof(af_t_S47), (unsigned)_Alignof(af_t_S47));
    fprintf(f, "NL S44 %zu %u\n", (size_t)sizeof(af_t_S44), (unsigned)_Alignof(af_t_S44));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NO P1/S7/L1 %zu\n", (size_t)offsetof(af_t_S7, f_L1));
    fprintf(f, "NO P1/S7/L2 %zu\n", (size_t)offsetof(af_t_S7, f_L2));
    fprintf(f, "NO P1/S7/S6/S4/L3 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_S4.f_L3));
    fprintf(f, "NO P1/S7/S6/L5 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_L5));
    fprintf(f, "NO P2/S20/L8 %zu\n", (size_t)offsetof(af_t_S20, f_L8));
    fprintf(f, "NO P2/S20/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_A10[0]));
    fprintf(f, "NO P2/S20/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_A10[1]));
    fprintf(f, "NO P2/S20/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_A10[2]));
    fprintf(f, "NO P2/S20/A10[3]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_A10[3]));
    fprintf(f, "NO P2/S20/A19[0]/S18/L11 %zu\n", (size_t)offsetof(af_t_S20, f_A19[0].f_L11));
    fprintf(f, "NO P2/S20/A19[0]/S18/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S20, f_A19[0].f_A13[0]));
    fprintf(f, "NO P2/S20/A19[0]/S18/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S20, f_A19[0].f_A13[1]));
    fprintf(f, "NO P2/S20/A19[0]/S18/L14 %zu\n", (size_t)offsetof(af_t_S20, f_A19[0].f_L14));
    fprintf(f, "NO P2/S20/A19[0]/S18/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S20, f_A19[0].f_A16[0]));
    fprintf(f, "NO P2/S20/A19[0]/S18/A16[1]/L15 %zu\n", (size_t)offsetof(af_t_S20, f_A19[0].f_A16[1]));
    fprintf(f, "NO P2/S20/A19[0]/S18/A16[2]/L15 %zu\n", (size_t)offsetof(af_t_S20, f_A19[0].f_A16[2]));
    fprintf(f, "NO P2/S20/A19[0]/S18/L17 %zu\n", (size_t)offsetof(af_t_S20, f_A19[0].f_L17));
    fprintf(f, "NO P3/S26/L21 %zu\n", (size_t)offsetof(af_t_S26, f_L21));
    fprintf(f, "NO P3/S26/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S26, f_A23[0]));
    fprintf(f, "NO P3/S26/A23[1]/L22 %zu\n", (size_t)offsetof(af_t_S26, f_A23[1]));
    fprintf(f, "NO P3/S26/L24 %zu\n", (size_t)offsetof(af_t_S26, f_L24));
    fprintf(f, "NO P3/S26/L25 %zu\n", (size_t)offsetof(af_t_S26, f_L25));
    fprintf(f, "NO P4/S31/L27 %zu\n", (size_t)offsetof(af_t_S31, f_L27));
    fprintf(f, "NO P4/S31/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S31, f_A29[0]));
    fprintf(f, "NO P4/S31/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S31, f_A29[1]));
    fprintf(f, "NO P4/S31/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S31, f_A29[2]));
    fprintf(f, "NO P4/S31/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S31, f_A29[3]));
    fprintf(f, "NO P4/S31/L30 %zu\n", (size_t)offsetof(af_t_S31, f_L30));
    fprintf(f, "NO P5/S38/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S38, f_A33[0]));
    fprintf(f, "NO P5/S38/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S38, f_A35[0]));
    fprintf(f, "NO P5/S38/L36 %zu\n", (size_t)offsetof(af_t_S38, f_L36));
    fprintf(f, "NO P5/S38/L37 %zu\n", (size_t)offsetof(af_t_S38, f_L37));
    fprintf(f, "NO P6/S49/L39 %zu\n", (size_t)offsetof(af_t_S49, f_L39));
    fprintf(f, "NO P6/S49/L40 %zu\n", (size_t)offsetof(af_t_S49, f_L40));
    fprintf(f, "NO P6/S49/S47/S44/L41 %zu\n", (size_t)offsetof(af_t_S49, f_S47.f_S44.f_L41));
    fprintf(f, "NO P6/S49/S47/S44/A43[0]/L42 %zu\n", (size_t)offsetof(af_t_S49, f_S47.f_S44.f_A43[0]));
    fprintf(f, "NO P6/S49/S47/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S49, f_S47.f_A46[0]));
    fprintf(f, "NO P6/S49/S47/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S49, f_S47.f_A46[1]));
    fprintf(f, "NO P6/S49/L48 %zu\n", (size_t)offsetof(af_t_S49, f_L48));
    fprintf(f, "NO P8/S53/L51 %zu\n", (size_t)offsetof(af_t_S53, f_L51));
    fprintf(f, "NO P8/S53/L52 %zu\n", (size_t)offsetof(af_t_S53, f_L52));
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
    af_r = (int8_t)((p_P2.f_A19[0].f_A13[1]) + (2));
    return af_r;
}
