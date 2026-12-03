/* AUTO-GENERATED native unit for case r999001-034. */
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
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NO P0/S2/L0 %zu\n", (size_t)offsetof(af_t_S2, f_L0));
    fprintf(f, "NO P0/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO RET/S12/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S12, f_A5[0]));
    fprintf(f, "NO RET/S12/L6 %zu\n", (size_t)offsetof(af_t_S12, f_L6));
    fprintf(f, "NO RET/S12/L7 %zu\n", (size_t)offsetof(af_t_S12, f_L7));
    fprintf(f, "NO RET/S12/L8 %zu\n", (size_t)offsetof(af_t_S12, f_L8));
    fprintf(f, "NO RET/S12/S11/L9 %zu\n", (size_t)offsetof(af_t_S12, f_S11.f_L9));
    fprintf(f, "NO RET/S12/S11/L10 %zu\n", (size_t)offsetof(af_t_S12, f_S11.f_L10));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_A5[0] = (int8_t)(p_P0.f_L1);
    af_r.f_L6 = (int32_t)(p_P0.f_L1);
    af_r.f_L7 = (float)((p_P0.f_L0) + (p_P0.f_L1));
    af_r.f_L8 = (int8_t)((p_P1) + (p_P0.f_L1));
    af_r.f_S11.f_L9 = (int8_t)(p_P0.f_L1);
    af_r.f_S11.f_L10 = (uint16_t)((p_P0.f_L0) + (p_P1));
    return af_r;
}
