/* AUTO-GENERATED native unit for case r777-020. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NO P0/S11/L0 %zu\n", (size_t)offsetof(af_t_S11, f_L0));
    fprintf(f, "NO P0/S11/S10/S5/L1 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_S5.f_L1));
    fprintf(f, "NO P0/S11/S10/S5/L2 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_S5.f_L2));
    fprintf(f, "NO P0/S11/S10/S5/L3 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_S5.f_L3));
    fprintf(f, "NO P0/S11/S10/S5/L4 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_S5.f_L4));
    fprintf(f, "NO P0/S11/S10/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A7[0]));
    fprintf(f, "NO P0/S11/S10/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A7[1]));
    fprintf(f, "NO P0/S11/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[0]));
    fprintf(f, "NO P0/S11/S10/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[1]));
    fprintf(f, "NO P2/S18/L13 %zu\n", (size_t)offsetof(af_t_S18, f_L13));
    fprintf(f, "NO P2/S18/L14 %zu\n", (size_t)offsetof(af_t_S18, f_L14));
    fprintf(f, "NO P2/S18/S17/L15 %zu\n", (size_t)offsetof(af_t_S18, f_S17.f_L15));
    fprintf(f, "NO P2/S18/S17/L16 %zu\n", (size_t)offsetof(af_t_S18, f_S17.f_L16));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_R_t af_r;
    af_r = (int8_t)((p_P0.f_L0) + (3));
    return af_r;
}
