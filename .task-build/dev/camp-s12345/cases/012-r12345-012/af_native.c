/* AUTO-GENERATED native unit for case r12345-012. */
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
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NO P0/S4/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S4, f_A1[0]));
    fprintf(f, "NO P0/S4/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S4, f_A1[1]));
    fprintf(f, "NO P0/S4/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S4, f_A3[0]));
    fprintf(f, "NO P2/S10/L6 %zu\n", (size_t)offsetof(af_t_S10, f_L6));
    fprintf(f, "NO P2/S10/L7 %zu\n", (size_t)offsetof(af_t_S10, f_L7));
    fprintf(f, "NO P2/S10/L8 %zu\n", (size_t)offsetof(af_t_S10, f_L8));
    fprintf(f, "NO P2/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P3/S19/S12/L11 %zu\n", (size_t)offsetof(af_t_S19, f_S12.f_L11));
    fprintf(f, "NO P3/S19/L13 %zu\n", (size_t)offsetof(af_t_S19, f_L13));
    fprintf(f, "NO P3/S19/S18/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_A15[0]));
    fprintf(f, "NO P3/S19/S18/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_A15[1]));
    fprintf(f, "NO P3/S19/S18/A15[2]/L14 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_A15[2]));
    fprintf(f, "NO P3/S19/S18/L16 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_L16));
    fprintf(f, "NO P3/S19/S18/L17 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_L17));
    fprintf(f, "NO P5/S25/L21 %zu\n", (size_t)offsetof(af_t_S25, f_L21));
    fprintf(f, "NO P5/S25/L22 %zu\n", (size_t)offsetof(af_t_S25, f_L22));
    fprintf(f, "NO P5/S25/S24/L23 %zu\n", (size_t)offsetof(af_t_S25, f_S24.f_L23));
    fprintf(f, "NO P6/S30/L26 %zu\n", (size_t)offsetof(af_t_S30, f_L26));
    fprintf(f, "NO P6/S30/L27 %zu\n", (size_t)offsetof(af_t_S30, f_L27));
    fprintf(f, "NO P6/S30/L28 %zu\n", (size_t)offsetof(af_t_S30, f_L28));
    fprintf(f, "NO P6/S30/L29 %zu\n", (size_t)offsetof(af_t_S30, f_L29));
    fprintf(f, "NO P7/S35/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S35, f_A32[0]));
    fprintf(f, "NO P7/S35/A32[1]/L31 %zu\n", (size_t)offsetof(af_t_S35, f_A32[1]));
    fprintf(f, "NO P7/S35/A32[2]/L31 %zu\n", (size_t)offsetof(af_t_S35, f_A32[2]));
    fprintf(f, "NO P7/S35/L33 %zu\n", (size_t)offsetof(af_t_S35, f_L33));
    fprintf(f, "NO P7/S35/L34 %zu\n", (size_t)offsetof(af_t_S35, f_L34));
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
    af_r = (uint16_t)((p_P6.f_L26) + (p_P3.f_S18.f_L17));
    return af_r;
}
