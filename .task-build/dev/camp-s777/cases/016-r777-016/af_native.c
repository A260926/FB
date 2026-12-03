/* AUTO-GENERATED native unit for case r777-016. */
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
    fprintf(f, "NO RET/S11/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S11, f_A3[0]));
    fprintf(f, "NO RET/S11/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S11, f_A5[0]));
    fprintf(f, "NO RET/S11/A5[1]/L4 %zu\n", (size_t)offsetof(af_t_S11, f_A5[1]));
    fprintf(f, "NO RET/S11/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S11, f_A7[0]));
    fprintf(f, "NO RET/S11/L8 %zu\n", (size_t)offsetof(af_t_S11, f_L8));
    fprintf(f, "NO RET/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0]));
    fprintf(f, "NO RET/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_A3[0] = (int8_t)((p_P1) + (2));
    af_r.f_A5[0] = (int32_t)((p_P0) + (3));
    af_r.f_A5[1] = (int32_t)((p_P1) + (p_P0));
    af_r.f_A7[0] = (int32_t)((p_P0) + (1));
    af_r.f_L8 = (int8_t)(p_P1);
    af_r.f_A10[0] = (int8_t)(p_P1);
    af_r.f_A10[1] = (int8_t)(p_P1);
    return af_r;
}
