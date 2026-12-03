/* AUTO-GENERATED native unit for case r2026-022. */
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
    fprintf(f, "NO RET/S11/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S11, f_A2[0]));
    fprintf(f, "NO RET/S11/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S11, f_A2[1]));
    fprintf(f, "NO RET/S11/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S11, f_A2[2]));
    fprintf(f, "NO RET/S11/A2[3]/L1 %zu\n", (size_t)offsetof(af_t_S11, f_A2[3]));
    fprintf(f, "NO RET/S11/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A4[0]));
    fprintf(f, "NO RET/S11/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_A4[1]));
    fprintf(f, "NO RET/S11/L5 %zu\n", (size_t)offsetof(af_t_S11, f_L5));
    fprintf(f, "NO RET/S11/L6 %zu\n", (size_t)offsetof(af_t_S11, f_L6));
    fprintf(f, "NO RET/S11/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A8[0]));
    fprintf(f, "NO RET/S11/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A8[1]));
    fprintf(f, "NO RET/S11/A8[2]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A8[2]));
    fprintf(f, "NO RET/S11/A8[3]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A8[3]));
    fprintf(f, "NO RET/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0]));
    fprintf(f, "NO RET/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1]));
    fprintf(f, "NO RET/S11/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[2]));
    fprintf(f, "NO RET/S11/A10[3]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[3]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;

af_R_t af_native_fn(af_arg_P0_t p_P0) {
    af_obs_P0 = p_P0;
    af_R_t af_r;
    af_r.f_A2[0] = (uint64_t)((p_P0) + (p_P0));
    af_r.f_A2[1] = (uint64_t)(p_P0);
    af_r.f_A2[2] = (uint64_t)(p_P0);
    af_r.f_A2[3] = (uint64_t)((p_P0) + (3));
    af_r.f_A4[0] = (double)(p_P0);
    af_r.f_A4[1] = (double)(p_P0);
    af_r.f_L5 = (uint64_t)(p_P0);
    af_r.f_L6 = (double)((p_P0) + (2));
    af_r.f_A8[0] = (float)((p_P0) + (3));
    af_r.f_A8[1] = (float)((p_P0) + (2));
    af_r.f_A8[2] = (float)(p_P0);
    af_r.f_A8[3] = (float)((p_P0) + (3));
    af_r.f_A10[0] = (int32_t)(p_P0);
    af_r.f_A10[1] = (int32_t)((p_P0) + (3));
    af_r.f_A10[2] = (int32_t)(p_P0);
    af_r.f_A10[3] = (int32_t)((p_P0) + (p_P0));
    return af_r;
}
