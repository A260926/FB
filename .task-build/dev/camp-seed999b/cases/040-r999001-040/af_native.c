/* AUTO-GENERATED native unit for case r999001-040. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S2 %zu %u\n", (size_t)sizeof(af_t_S2), (unsigned)_Alignof(af_t_S2));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NO P1/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO P2/S14/A11[0]/S10/L3 %zu\n", (size_t)offsetof(af_t_S14, f_A11[0].f_L3));
    fprintf(f, "NO P2/S14/A11[0]/S10/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S14, f_A11[0].f_A5[0]));
    fprintf(f, "NO P2/S14/A11[0]/S10/L6 %zu\n", (size_t)offsetof(af_t_S14, f_A11[0].f_L6));
    fprintf(f, "NO P2/S14/A11[0]/S10/L7 %zu\n", (size_t)offsetof(af_t_S14, f_A11[0].f_L7));
    fprintf(f, "NO P2/S14/A11[0]/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S14, f_A11[0].f_A9[0]));
    fprintf(f, "NO P2/S14/A11[1]/S10/L3 %zu\n", (size_t)offsetof(af_t_S14, f_A11[1].f_L3));
    fprintf(f, "NO P2/S14/A11[1]/S10/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S14, f_A11[1].f_A5[0]));
    fprintf(f, "NO P2/S14/A11[1]/S10/L6 %zu\n", (size_t)offsetof(af_t_S14, f_A11[1].f_L6));
    fprintf(f, "NO P2/S14/A11[1]/S10/L7 %zu\n", (size_t)offsetof(af_t_S14, f_A11[1].f_L7));
    fprintf(f, "NO P2/S14/A11[1]/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S14, f_A11[1].f_A9[0]));
    fprintf(f, "NO P2/S14/A11[2]/S10/L3 %zu\n", (size_t)offsetof(af_t_S14, f_A11[2].f_L3));
    fprintf(f, "NO P2/S14/A11[2]/S10/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S14, f_A11[2].f_A5[0]));
    fprintf(f, "NO P2/S14/A11[2]/S10/L6 %zu\n", (size_t)offsetof(af_t_S14, f_A11[2].f_L6));
    fprintf(f, "NO P2/S14/A11[2]/S10/L7 %zu\n", (size_t)offsetof(af_t_S14, f_A11[2].f_L7));
    fprintf(f, "NO P2/S14/A11[2]/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S14, f_A11[2].f_A9[0]));
    fprintf(f, "NO P2/S14/A11[3]/S10/L3 %zu\n", (size_t)offsetof(af_t_S14, f_A11[3].f_L3));
    fprintf(f, "NO P2/S14/A11[3]/S10/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S14, f_A11[3].f_A5[0]));
    fprintf(f, "NO P2/S14/A11[3]/S10/L6 %zu\n", (size_t)offsetof(af_t_S14, f_A11[3].f_L6));
    fprintf(f, "NO P2/S14/A11[3]/S10/L7 %zu\n", (size_t)offsetof(af_t_S14, f_A11[3].f_L7));
    fprintf(f, "NO P2/S14/A11[3]/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S14, f_A11[3].f_A9[0]));
    fprintf(f, "NO P2/S14/L12 %zu\n", (size_t)offsetof(af_t_S14, f_L12));
    fprintf(f, "NO P2/S14/L13 %zu\n", (size_t)offsetof(af_t_S14, f_L13));
    fprintf(f, "NO P3/S22/L15 %zu\n", (size_t)offsetof(af_t_S22, f_L15));
    fprintf(f, "NO P3/S22/S21/L16 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_L16));
    fprintf(f, "NO P3/S22/S21/L17 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_L17));
    fprintf(f, "NO P3/S22/S21/L18 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_L18));
    fprintf(f, "NO P3/S22/S21/L19 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_L19));
    fprintf(f, "NO P3/S22/S21/L20 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_L20));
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
    af_r = (double)(p_P2.f_A11[3].f_L6);
    return af_r;
}
