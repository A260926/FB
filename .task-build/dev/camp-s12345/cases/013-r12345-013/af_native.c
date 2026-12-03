/* AUTO-GENERATED native unit for case r12345-013. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S29 %zu %u\n", (size_t)sizeof(af_t_S29), (unsigned)_Alignof(af_t_S29));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NO P1/S12/L1 %zu\n", (size_t)offsetof(af_t_S12, f_L1));
    fprintf(f, "NO P1/S12/S8/L2 %zu\n", (size_t)offsetof(af_t_S12, f_S8.f_L2));
    fprintf(f, "NO P1/S12/S8/L3 %zu\n", (size_t)offsetof(af_t_S12, f_S8.f_L3));
    fprintf(f, "NO P1/S12/S8/L4 %zu\n", (size_t)offsetof(af_t_S12, f_S8.f_L4));
    fprintf(f, "NO P1/S12/S8/L5 %zu\n", (size_t)offsetof(af_t_S12, f_S8.f_L5));
    fprintf(f, "NO P1/S12/S8/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S12, f_S8.f_A7[0]));
    fprintf(f, "NO P1/S12/S8/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S12, f_S8.f_A7[1]));
    fprintf(f, "NO P1/S12/S8/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S12, f_S8.f_A7[2]));
    fprintf(f, "NO P1/S12/S8/A7[3]/L6 %zu\n", (size_t)offsetof(af_t_S12, f_S8.f_A7[3]));
    fprintf(f, "NO P1/S12/L9 %zu\n", (size_t)offsetof(af_t_S12, f_L9));
    fprintf(f, "NO P1/S12/L10 %zu\n", (size_t)offsetof(af_t_S12, f_L10));
    fprintf(f, "NO P1/S12/L11 %zu\n", (size_t)offsetof(af_t_S12, f_L11));
    fprintf(f, "NO P4/S20/L15 %zu\n", (size_t)offsetof(af_t_S20, f_L15));
    fprintf(f, "NO P4/S20/S17/L16 %zu\n", (size_t)offsetof(af_t_S20, f_S17.f_L16));
    fprintf(f, "NO P4/S20/L18 %zu\n", (size_t)offsetof(af_t_S20, f_L18));
    fprintf(f, "NO P4/S20/L19 %zu\n", (size_t)offsetof(af_t_S20, f_L19));
    fprintf(f, "NO P6/S29/L22 %zu\n", (size_t)offsetof(af_t_S29, f_L22));
    fprintf(f, "NO P6/S29/S26/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S29, f_S26.f_A24[0]));
    fprintf(f, "NO P6/S29/S26/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S29, f_S26.f_A24[1]));
    fprintf(f, "NO P6/S29/S26/A24[2]/L23 %zu\n", (size_t)offsetof(af_t_S29, f_S26.f_A24[2]));
    fprintf(f, "NO P6/S29/S26/L25 %zu\n", (size_t)offsetof(af_t_S29, f_S26.f_L25));
    fprintf(f, "NO P6/S29/L27 %zu\n", (size_t)offsetof(af_t_S29, f_L27));
    fprintf(f, "NO P6/S29/L28 %zu\n", (size_t)offsetof(af_t_S29, f_L28));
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

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_obs_P7 = p_P7;
    af_R_t af_r;
    af_r = (double)(p_P1.f_S8.f_A7[0]);
    return af_r;
}
