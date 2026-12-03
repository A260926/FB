/* AUTO-GENERATED native unit for case r12345-018. */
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
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NO P0/S4/L0 %zu\n", (size_t)offsetof(af_t_S4, f_L0));
    fprintf(f, "NO P0/S4/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S4, f_A2[0]));
    fprintf(f, "NO P0/S4/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S4, f_A2[1]));
    fprintf(f, "NO P0/S4/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S4, f_A2[2]));
    fprintf(f, "NO P0/S4/L3 %zu\n", (size_t)offsetof(af_t_S4, f_L3));
    fprintf(f, "NO P1/S11/S10/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A6[0]));
    fprintf(f, "NO P1/S11/S10/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A6[1]));
    fprintf(f, "NO P1/S11/S10/L7 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L7));
    fprintf(f, "NO P1/S11/S10/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L8));
    fprintf(f, "NO P1/S11/S10/L9 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L9));
    fprintf(f, "NO P5/S22/L15 %zu\n", (size_t)offsetof(af_t_S22, f_L15));
    fprintf(f, "NO P5/S22/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S22, f_A17[0]));
    fprintf(f, "NO P5/S22/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S22, f_A17[1]));
    fprintf(f, "NO P5/S22/A17[2]/L16 %zu\n", (size_t)offsetof(af_t_S22, f_A17[2]));
    fprintf(f, "NO P5/S22/L18 %zu\n", (size_t)offsetof(af_t_S22, f_L18));
    fprintf(f, "NO P5/S22/L19 %zu\n", (size_t)offsetof(af_t_S22, f_L19));
    fprintf(f, "NO P5/S22/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S22, f_A21[0]));
    fprintf(f, "NO P5/S22/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S22, f_A21[1]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_R_t af_r;
    af_r = (int32_t)((p_P3) + (2));
    return af_r;
}
