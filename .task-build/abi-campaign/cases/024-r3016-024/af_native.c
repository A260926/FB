/* AUTO-GENERATED native unit for case r3016-024. */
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
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S54 %zu %u\n", (size_t)sizeof(af_t_S54), (unsigned)_Alignof(af_t_S54));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S52 %zu %u\n", (size_t)sizeof(af_t_S52), (unsigned)_Alignof(af_t_S52));
    fprintf(f, "NO P1/S4/L1 %zu\n", (size_t)offsetof(af_t_S4, f_L1));
    fprintf(f, "NO P1/S4/L2 %zu\n", (size_t)offsetof(af_t_S4, f_L2));
    fprintf(f, "NO P1/S4/L3 %zu\n", (size_t)offsetof(af_t_S4, f_L3));
    fprintf(f, "NO P4/S12/L7 %zu\n", (size_t)offsetof(af_t_S12, f_L7));
    fprintf(f, "NO P4/S12/L8 %zu\n", (size_t)offsetof(af_t_S12, f_L8));
    fprintf(f, "NO P4/S12/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S12, f_A10[0]));
    fprintf(f, "NO P4/S12/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S12, f_A10[1]));
    fprintf(f, "NO P4/S12/L11 %zu\n", (size_t)offsetof(af_t_S12, f_L11));
    fprintf(f, "NO P7/S24/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S24, f_A16[0]));
    fprintf(f, "NO P7/S24/A16[1]/L15 %zu\n", (size_t)offsetof(af_t_S24, f_A16[1]));
    fprintf(f, "NO P7/S24/A16[2]/L15 %zu\n", (size_t)offsetof(af_t_S24, f_A16[2]));
    fprintf(f, "NO P7/S24/L17 %zu\n", (size_t)offsetof(af_t_S24, f_L17));
    fprintf(f, "NO P7/S24/A23[0]/S22/L18 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0].f_L18));
    fprintf(f, "NO P7/S24/A23[0]/S22/L19 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0].f_L19));
    fprintf(f, "NO P7/S24/A23[0]/S22/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0].f_A21[0]));
    fprintf(f, "NO P7/S24/A23[0]/S22/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0].f_A21[1]));
    fprintf(f, "NO P7/S24/A23[0]/S22/A21[2]/L20 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0].f_A21[2]));
    fprintf(f, "NO P7/S24/A23[0]/S22/A21[3]/L20 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0].f_A21[3]));
    fprintf(f, "NO P9/S30/L26 %zu\n", (size_t)offsetof(af_t_S30, f_L26));
    fprintf(f, "NO P9/S30/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S30, f_A28[0]));
    fprintf(f, "NO P9/S30/A28[1]/L27 %zu\n", (size_t)offsetof(af_t_S30, f_A28[1]));
    fprintf(f, "NO P9/S30/L29 %zu\n", (size_t)offsetof(af_t_S30, f_L29));
    fprintf(f, "NO P11/S54/S34/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S54, f_S34.f_A33[0]));
    fprintf(f, "NO P11/S54/S34/A33[1]/L32 %zu\n", (size_t)offsetof(af_t_S54, f_S34.f_A33[1]));
    fprintf(f, "NO P11/S54/S34/A33[2]/L32 %zu\n", (size_t)offsetof(af_t_S54, f_S34.f_A33[2]));
    fprintf(f, "NO P11/S54/S34/A33[3]/L32 %zu\n", (size_t)offsetof(af_t_S54, f_S34.f_A33[3]));
    fprintf(f, "NO P11/S54/A36[0]/L35 %zu\n", (size_t)offsetof(af_t_S54, f_A36[0]));
    fprintf(f, "NO P11/S54/L37 %zu\n", (size_t)offsetof(af_t_S54, f_L37));
    fprintf(f, "NO P11/S54/A40[0]/S39/L38 %zu\n", (size_t)offsetof(af_t_S54, f_A40[0].f_L38));
    fprintf(f, "NO P11/S54/A40[1]/S39/L38 %zu\n", (size_t)offsetof(af_t_S54, f_A40[1].f_L38));
    fprintf(f, "NO P11/S54/A40[2]/S39/L38 %zu\n", (size_t)offsetof(af_t_S54, f_A40[2].f_L38));
    fprintf(f, "NO P11/S54/A40[3]/S39/L38 %zu\n", (size_t)offsetof(af_t_S54, f_A40[3].f_L38));
    fprintf(f, "NO P11/S54/S53/L41 %zu\n", (size_t)offsetof(af_t_S54, f_S53.f_L41));
    fprintf(f, "NO P11/S54/S53/S52/A43[0]/L42 %zu\n", (size_t)offsetof(af_t_S54, f_S53.f_S52.f_A43[0]));
    fprintf(f, "NO P11/S54/S53/S52/A45[0]/L44 %zu\n", (size_t)offsetof(af_t_S54, f_S53.f_S52.f_A45[0]));
    fprintf(f, "NO P11/S54/S53/S52/A45[1]/L44 %zu\n", (size_t)offsetof(af_t_S54, f_S53.f_S52.f_A45[1]));
    fprintf(f, "NO P11/S54/S53/S52/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S54, f_S53.f_S52.f_A47[0]));
    fprintf(f, "NO P11/S54/S53/S52/A49[0]/L48 %zu\n", (size_t)offsetof(af_t_S54, f_S53.f_S52.f_A49[0]));
    fprintf(f, "NO P11/S54/S53/S52/A51[0]/L50 %zu\n", (size_t)offsetof(af_t_S54, f_S53.f_S52.f_A51[0]));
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
    af_r = (uint64_t)((p_P7.f_A23[0].f_A21[1]) + (p_P7.f_A23[0].f_A21[2]));
    return af_r;
}
