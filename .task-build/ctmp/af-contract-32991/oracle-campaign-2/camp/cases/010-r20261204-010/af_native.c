/* AUTO-GENERATED native unit for case r20261204-010. */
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
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S40 %zu %u\n", (size_t)sizeof(af_t_S40), (unsigned)_Alignof(af_t_S40));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NO P0/S5/L0 %zu\n", (size_t)offsetof(af_t_S5, f_L0));
    fprintf(f, "NO P0/S5/L1 %zu\n", (size_t)offsetof(af_t_S5, f_L1));
    fprintf(f, "NO P0/S5/L2 %zu\n", (size_t)offsetof(af_t_S5, f_L2));
    fprintf(f, "NO P0/S5/L3 %zu\n", (size_t)offsetof(af_t_S5, f_L3));
    fprintf(f, "NO P0/S5/L4 %zu\n", (size_t)offsetof(af_t_S5, f_L4));
    fprintf(f, "NO P1/S28/S16/L6 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_L6));
    fprintf(f, "NO P1/S28/S16/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_A8[0]));
    fprintf(f, "NO P1/S28/S16/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_A8[1]));
    fprintf(f, "NO P1/S28/S16/S15/L9 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_S15.f_L9));
    fprintf(f, "NO P1/S28/S16/S15/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_S15.f_A11[0]));
    fprintf(f, "NO P1/S28/S16/S15/L12 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_S15.f_L12));
    fprintf(f, "NO P1/S28/S16/S15/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_S15.f_A14[0]));
    fprintf(f, "NO P1/S28/S16/S15/A14[1]/L13 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_S15.f_A14[1]));
    fprintf(f, "NO P1/S28/S16/S15/A14[2]/L13 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_S15.f_A14[2]));
    fprintf(f, "NO P1/S28/S16/S15/A14[3]/L13 %zu\n", (size_t)offsetof(af_t_S28, f_S16.f_S15.f_A14[3]));
    fprintf(f, "NO P1/S28/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S28, f_A18[0]));
    fprintf(f, "NO P1/S28/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S28, f_A18[1]));
    fprintf(f, "NO P1/S28/A18[2]/L17 %zu\n", (size_t)offsetof(af_t_S28, f_A18[2]));
    fprintf(f, "NO P1/S28/A18[3]/L17 %zu\n", (size_t)offsetof(af_t_S28, f_A18[3]));
    fprintf(f, "NO P1/S28/L19 %zu\n", (size_t)offsetof(af_t_S28, f_L19));
    fprintf(f, "NO P1/S28/L20 %zu\n", (size_t)offsetof(af_t_S28, f_L20));
    fprintf(f, "NO P1/S28/A27[0]/S26/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A27[0].f_A22[0]));
    fprintf(f, "NO P1/S28/A27[0]/S26/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S28, f_A27[0].f_A24[0]));
    fprintf(f, "NO P1/S28/A27[0]/S26/L25 %zu\n", (size_t)offsetof(af_t_S28, f_A27[0].f_L25));
    fprintf(f, "NO P2/S31/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S31, f_A30[0]));
    fprintf(f, "NO P2/S31/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S31, f_A30[1]));
    fprintf(f, "NO P4/S40/S36/L33 %zu\n", (size_t)offsetof(af_t_S40, f_S36.f_L33));
    fprintf(f, "NO P4/S40/S36/L34 %zu\n", (size_t)offsetof(af_t_S40, f_S36.f_L34));
    fprintf(f, "NO P4/S40/S36/L35 %zu\n", (size_t)offsetof(af_t_S40, f_S36.f_L35));
    fprintf(f, "NO P4/S40/L37 %zu\n", (size_t)offsetof(af_t_S40, f_L37));
    fprintf(f, "NO P4/S40/L38 %zu\n", (size_t)offsetof(af_t_S40, f_L38));
    fprintf(f, "NO P4/S40/L39 %zu\n", (size_t)offsetof(af_t_S40, f_L39));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_R_t af_r;
    af_r = (double)(p_P3);
    return af_r;
}
