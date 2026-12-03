/* AUTO-GENERATED native unit for case r999001-010. */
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
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NO P1/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO RET/S13/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S13, f_A4[0]));
    fprintf(f, "NO RET/S13/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S13, f_A4[1]));
    fprintf(f, "NO RET/S13/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S13, f_A4[2]));
    fprintf(f, "NO RET/S13/A4[3]/L3 %zu\n", (size_t)offsetof(af_t_S13, f_A4[3]));
    fprintf(f, "NO RET/S13/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S13, f_A6[0]));
    fprintf(f, "NO RET/S13/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S13, f_A6[1]));
    fprintf(f, "NO RET/S13/L7 %zu\n", (size_t)offsetof(af_t_S13, f_L7));
    fprintf(f, "NO RET/S13/L8 %zu\n", (size_t)offsetof(af_t_S13, f_L8));
    fprintf(f, "NO RET/S13/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0]));
    fprintf(f, "NO RET/S13/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S13, f_A10[1]));
    fprintf(f, "NO RET/S13/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S13, f_A10[2]));
    fprintf(f, "NO RET/S13/A10[3]/L9 %zu\n", (size_t)offsetof(af_t_S13, f_A10[3]));
    fprintf(f, "NO RET/S13/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S13, f_A12[0]));
    fprintf(f, "NO RET/S13/A12[1]/L11 %zu\n", (size_t)offsetof(af_t_S13, f_A12[1]));
    fprintf(f, "NO RET/S13/A12[2]/L11 %zu\n", (size_t)offsetof(af_t_S13, f_A12[2]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_A4[0] = (uint64_t)((p_P0) + (p_P1.f_L1));
    af_r.f_A4[1] = (uint64_t)((p_P0) + (2));
    af_r.f_A4[2] = (uint64_t)(p_P1.f_L1);
    af_r.f_A4[3] = (uint64_t)((p_P1.f_L1) + (p_P1.f_L1));
    af_r.f_A6[0] = (double)(p_P0);
    af_r.f_A6[1] = (double)((p_P0) + (1));
    af_r.f_L7 = (uint64_t)((p_P0) + (3));
    af_r.f_L8 = (double)(p_P1.f_L1);
    af_r.f_A10[0] = (float)(p_P1.f_L1);
    af_r.f_A10[1] = (float)(p_P1.f_L1);
    af_r.f_A10[2] = (float)((p_P0) + (1));
    af_r.f_A10[3] = (float)((p_P0) + (p_P1.f_L1));
    af_r.f_A12[0] = (int32_t)((p_P0) + (2));
    af_r.f_A12[1] = (int32_t)((p_P0) + (2));
    af_r.f_A12[2] = (int32_t)((p_P0) + (2));
    return af_r;
}
