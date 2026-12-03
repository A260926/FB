/* AUTO-GENERATED native unit for case r999001-020. */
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
    fprintf(f, "NO P0/S2/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S2, f_A1[0]));
    fprintf(f, "NO P0/S2/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S2, f_A1[1]));
    fprintf(f, "NO P0/S2/A1[2]/L0 %zu\n", (size_t)offsetof(af_t_S2, f_A1[2]));
    fprintf(f, "NO RET/S14/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S14, f_A5[0]));
    fprintf(f, "NO RET/S14/A5[1]/L4 %zu\n", (size_t)offsetof(af_t_S14, f_A5[1]));
    fprintf(f, "NO RET/S14/A5[2]/L4 %zu\n", (size_t)offsetof(af_t_S14, f_A5[2]));
    fprintf(f, "NO RET/S14/A5[3]/L4 %zu\n", (size_t)offsetof(af_t_S14, f_A5[3]));
    fprintf(f, "NO RET/S14/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S14, f_A7[0]));
    fprintf(f, "NO RET/S14/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S14, f_A7[1]));
    fprintf(f, "NO RET/S14/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S14, f_A7[2]));
    fprintf(f, "NO RET/S14/L8 %zu\n", (size_t)offsetof(af_t_S14, f_L8));
    fprintf(f, "NO RET/S14/L9 %zu\n", (size_t)offsetof(af_t_S14, f_L9));
    fprintf(f, "NO RET/S14/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S14, f_A11[0]));
    fprintf(f, "NO RET/S14/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S14, f_A11[1]));
    fprintf(f, "NO RET/S14/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S14, f_A11[2]));
    fprintf(f, "NO RET/S14/A11[3]/L10 %zu\n", (size_t)offsetof(af_t_S14, f_A11[3]));
    fprintf(f, "NO RET/S14/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S14, f_A13[0]));
    fprintf(f, "NO RET/S14/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S14, f_A13[1]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_A5[0] = (uint64_t)((p_P0.f_A1[1]) + (3));
    af_r.f_A5[1] = (uint64_t)((p_P1) + (p_P1));
    af_r.f_A5[2] = (uint64_t)((p_P0.f_A1[0]) + (1));
    af_r.f_A5[3] = (uint64_t)(p_P0.f_A1[2]);
    af_r.f_A7[0] = (double)((p_P0.f_A1[1]) + (1));
    af_r.f_A7[1] = (double)(p_P0.f_A1[2]);
    af_r.f_A7[2] = (double)(p_P0.f_A1[2]);
    af_r.f_L8 = (uint64_t)((p_P0.f_A1[1]) + (1));
    af_r.f_L9 = (double)(p_P0.f_A1[2]);
    af_r.f_A11[0] = (float)((p_P0.f_A1[2]) + (3));
    af_r.f_A11[1] = (float)((p_P0.f_A1[2]) + (2));
    af_r.f_A11[2] = (float)((p_P0.f_A1[1]) + (3));
    af_r.f_A11[3] = (float)(p_P0.f_A1[1]);
    af_r.f_A13[0] = (int32_t)(p_P0.f_A1[2]);
    af_r.f_A13[1] = (int32_t)((p_P0.f_A1[0]) + (p_P0.f_A1[2]));
    return af_r;
}
