/* AUTO-GENERATED native unit for case r999001-037. */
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
    fprintf(f, "NL S2 %zu %u\n", (size_t)sizeof(af_t_S2), (unsigned)_Alignof(af_t_S2));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NO P1/S6/A3[0]/S2/L1 %zu\n", (size_t)offsetof(af_t_S6, f_A3[0].f_L1));
    fprintf(f, "NO P1/S6/A3[1]/S2/L1 %zu\n", (size_t)offsetof(af_t_S6, f_A3[1].f_L1));
    fprintf(f, "NO P1/S6/A3[2]/S2/L1 %zu\n", (size_t)offsetof(af_t_S6, f_A3[2].f_L1));
    fprintf(f, "NO P1/S6/A3[3]/S2/L1 %zu\n", (size_t)offsetof(af_t_S6, f_A3[3].f_L1));
    fprintf(f, "NO P1/S6/L4 %zu\n", (size_t)offsetof(af_t_S6, f_L4));
    fprintf(f, "NO P1/S6/L5 %zu\n", (size_t)offsetof(af_t_S6, f_L5));
    fprintf(f, "NO P2/S17/L7 %zu\n", (size_t)offsetof(af_t_S17, f_L7));
    fprintf(f, "NO P2/S17/S14/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S17, f_S14.f_A9[0]));
    fprintf(f, "NO P2/S17/S14/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S17, f_S14.f_A11[0]));
    fprintf(f, "NO P2/S17/S14/L12 %zu\n", (size_t)offsetof(af_t_S17, f_S14.f_L12));
    fprintf(f, "NO P2/S17/S14/L13 %zu\n", (size_t)offsetof(af_t_S17, f_S14.f_L13));
    fprintf(f, "NO P2/S17/L15 %zu\n", (size_t)offsetof(af_t_S17, f_L15));
    fprintf(f, "NO P2/S17/L16 %zu\n", (size_t)offsetof(af_t_S17, f_L16));
    fprintf(f, "NO P3/S20/L18 %zu\n", (size_t)offsetof(af_t_S20, f_L18));
    fprintf(f, "NO P3/S20/L19 %zu\n", (size_t)offsetof(af_t_S20, f_L19));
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
    af_r = (uint64_t)((p_P2.f_L15) + (p_P2.f_L7));
    return af_r;
}
