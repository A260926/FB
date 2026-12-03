/* AUTO-GENERATED native unit for case r999001-013. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NO P1/S10/L1 %zu\n", (size_t)offsetof(af_t_S10, f_L1));
    fprintf(f, "NO P1/S10/A7[0]/S6/L2 %zu\n", (size_t)offsetof(af_t_S10, f_A7[0].f_L2));
    fprintf(f, "NO P1/S10/A7[0]/S6/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[0].f_A4[0]));
    fprintf(f, "NO P1/S10/A7[0]/S6/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[0].f_A4[1]));
    fprintf(f, "NO P1/S10/A7[0]/S6/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[0].f_A4[2]));
    fprintf(f, "NO P1/S10/A7[0]/S6/L5 %zu\n", (size_t)offsetof(af_t_S10, f_A7[0].f_L5));
    fprintf(f, "NO P1/S10/A7[1]/S6/L2 %zu\n", (size_t)offsetof(af_t_S10, f_A7[1].f_L2));
    fprintf(f, "NO P1/S10/A7[1]/S6/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[1].f_A4[0]));
    fprintf(f, "NO P1/S10/A7[1]/S6/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[1].f_A4[1]));
    fprintf(f, "NO P1/S10/A7[1]/S6/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[1].f_A4[2]));
    fprintf(f, "NO P1/S10/A7[1]/S6/L5 %zu\n", (size_t)offsetof(af_t_S10, f_A7[1].f_L5));
    fprintf(f, "NO P1/S10/A7[2]/S6/L2 %zu\n", (size_t)offsetof(af_t_S10, f_A7[2].f_L2));
    fprintf(f, "NO P1/S10/A7[2]/S6/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[2].f_A4[0]));
    fprintf(f, "NO P1/S10/A7[2]/S6/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[2].f_A4[1]));
    fprintf(f, "NO P1/S10/A7[2]/S6/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[2].f_A4[2]));
    fprintf(f, "NO P1/S10/A7[2]/S6/L5 %zu\n", (size_t)offsetof(af_t_S10, f_A7[2].f_L5));
    fprintf(f, "NO P1/S10/A7[3]/S6/L2 %zu\n", (size_t)offsetof(af_t_S10, f_A7[3].f_L2));
    fprintf(f, "NO P1/S10/A7[3]/S6/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[3].f_A4[0]));
    fprintf(f, "NO P1/S10/A7[3]/S6/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[3].f_A4[1]));
    fprintf(f, "NO P1/S10/A7[3]/S6/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A7[3].f_A4[2]));
    fprintf(f, "NO P1/S10/A7[3]/S6/L5 %zu\n", (size_t)offsetof(af_t_S10, f_A7[3].f_L5));
    fprintf(f, "NO P1/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S10, f_A9[0]));
    fprintf(f, "NO P1/S10/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S10, f_A9[1]));
    fprintf(f, "NO P1/S10/A9[2]/L8 %zu\n", (size_t)offsetof(af_t_S10, f_A9[2]));
    fprintf(f, "NO P2/S20/S15/L11 %zu\n", (size_t)offsetof(af_t_S20, f_S15.f_L11));
    fprintf(f, "NO P2/S20/S15/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S20, f_S15.f_A13[0]));
    fprintf(f, "NO P2/S20/S15/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S20, f_S15.f_A13[1]));
    fprintf(f, "NO P2/S20/S15/A13[2]/L12 %zu\n", (size_t)offsetof(af_t_S20, f_S15.f_A13[2]));
    fprintf(f, "NO P2/S20/S15/A13[3]/L12 %zu\n", (size_t)offsetof(af_t_S20, f_S15.f_A13[3]));
    fprintf(f, "NO P2/S20/S15/L14 %zu\n", (size_t)offsetof(af_t_S20, f_S15.f_L14));
    fprintf(f, "NO P2/S20/L16 %zu\n", (size_t)offsetof(af_t_S20, f_L16));
    fprintf(f, "NO P2/S20/L17 %zu\n", (size_t)offsetof(af_t_S20, f_L17));
    fprintf(f, "NO P2/S20/L18 %zu\n", (size_t)offsetof(af_t_S20, f_L18));
    fprintf(f, "NO P2/S20/L19 %zu\n", (size_t)offsetof(af_t_S20, f_L19));
    fprintf(f, "NO P3/S33/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S33, f_A22[0]));
    fprintf(f, "NO P3/S33/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S33, f_A22[1]));
    fprintf(f, "NO P3/S33/A32[0]/S31/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A24[0]));
    fprintf(f, "NO P3/S33/A32[0]/S31/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A24[1]));
    fprintf(f, "NO P3/S33/A32[0]/S31/A24[2]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A24[2]));
    fprintf(f, "NO P3/S33/A32[0]/S31/A24[3]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A24[3]));
    fprintf(f, "NO P3/S33/A32[0]/S31/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A26[0]));
    fprintf(f, "NO P3/S33/A32[0]/S31/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_L27));
    fprintf(f, "NO P3/S33/A32[0]/S31/L28 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_L28));
    fprintf(f, "NO P3/S33/A32[0]/S31/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A30[0]));
    fprintf(f, "NO P3/S33/A32[0]/S31/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A30[1]));
    fprintf(f, "NO P3/S33/A32[0]/S31/A30[2]/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A30[2]));
    fprintf(f, "NO P3/S33/A32[0]/S31/A30[3]/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A32[0].f_A30[3]));
    fprintf(f, "NO P3/S33/A32[1]/S31/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A24[0]));
    fprintf(f, "NO P3/S33/A32[1]/S31/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A24[1]));
    fprintf(f, "NO P3/S33/A32[1]/S31/A24[2]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A24[2]));
    fprintf(f, "NO P3/S33/A32[1]/S31/A24[3]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A24[3]));
    fprintf(f, "NO P3/S33/A32[1]/S31/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A26[0]));
    fprintf(f, "NO P3/S33/A32[1]/S31/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_L27));
    fprintf(f, "NO P3/S33/A32[1]/S31/L28 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_L28));
    fprintf(f, "NO P3/S33/A32[1]/S31/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A30[0]));
    fprintf(f, "NO P3/S33/A32[1]/S31/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A30[1]));
    fprintf(f, "NO P3/S33/A32[1]/S31/A30[2]/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A30[2]));
    fprintf(f, "NO P3/S33/A32[1]/S31/A30[3]/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A32[1].f_A30[3]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_R_t af_r;
    af_r = (uint64_t)(p_P3.f_A32[0].f_A30[3]);
    return af_r;
}
