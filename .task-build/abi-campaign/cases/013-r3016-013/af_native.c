/* AUTO-GENERATED native unit for case r3016-013. */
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
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NO P3/S5/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S5, f_A4[0]));
    fprintf(f, "NO P5/S8/L7 %zu\n", (size_t)offsetof(af_t_S8, f_L7));
    fprintf(f, "NO RET/S13/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0]));
    fprintf(f, "NO RET/S13/L11 %zu\n", (size_t)offsetof(af_t_S13, f_L11));
    fprintf(f, "NO RET/S13/L12 %zu\n", (size_t)offsetof(af_t_S13, f_L12));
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
    af_r.f_A10[0] = (int8_t)((p_P0) + (p_P2));
    af_r.f_L11 = (int8_t)(p_P1);
    af_r.f_L12 = (uint16_t)((p_P4) + (p_P3.f_A4[0]));
    return af_r;
}
