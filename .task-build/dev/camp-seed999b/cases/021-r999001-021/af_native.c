/* AUTO-GENERATED native unit for case r999001-021. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NO P0/S7/L0 %zu\n", (size_t)offsetof(af_t_S7, f_L0));
    fprintf(f, "NO P0/S7/S6/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_A2[0]));
    fprintf(f, "NO P0/S7/S6/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_A2[1]));
    fprintf(f, "NO P0/S7/S6/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_A2[2]));
    fprintf(f, "NO P0/S7/S6/L3 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_L3));
    fprintf(f, "NO P0/S7/S6/L4 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_L4));
    fprintf(f, "NO P0/S7/S6/L5 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_L5));
    fprintf(f, "NO RET/S18/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A9[0]));
    fprintf(f, "NO RET/S18/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A9[1]));
    fprintf(f, "NO RET/S18/A9[2]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A9[2]));
    fprintf(f, "NO RET/S18/A9[3]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A9[3]));
    fprintf(f, "NO RET/S18/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0]));
    fprintf(f, "NO RET/S18/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1]));
    fprintf(f, "NO RET/S18/L12 %zu\n", (size_t)offsetof(af_t_S18, f_L12));
    fprintf(f, "NO RET/S18/L13 %zu\n", (size_t)offsetof(af_t_S18, f_L13));
    fprintf(f, "NO RET/S18/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A15[0]));
    fprintf(f, "NO RET/S18/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A15[1]));
    fprintf(f, "NO RET/S18/A15[2]/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A15[2]));
    fprintf(f, "NO RET/S18/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0]));
    fprintf(f, "NO RET/S18/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[1]));
    fprintf(f, "NO RET/S18/A17[2]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[2]));
    fprintf(f, "NO RET/S18/A17[3]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[3]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;

af_R_t af_native_fn(af_arg_P0_t p_P0) {
    af_obs_P0 = p_P0;
    af_R_t af_r;
    af_r.f_A9[0] = (uint64_t)((p_P0.f_S6.f_L5) + (2));
    af_r.f_A9[1] = (uint64_t)(p_P0.f_S6.f_A2[2]);
    af_r.f_A9[2] = (uint64_t)((p_P0.f_S6.f_A2[1]) + (p_P0.f_S6.f_L5));
    af_r.f_A9[3] = (uint64_t)((p_P0.f_S6.f_L5) + (1));
    af_r.f_A11[0] = (double)((p_P0.f_S6.f_A2[1]) + (p_P0.f_S6.f_L5));
    af_r.f_A11[1] = (double)(p_P0.f_L0);
    af_r.f_L12 = (uint64_t)((p_P0.f_S6.f_L3) + (2));
    af_r.f_L13 = (double)((p_P0.f_S6.f_L3) + (p_P0.f_S6.f_A2[1]));
    af_r.f_A15[0] = (float)((p_P0.f_S6.f_L5) + (p_P0.f_S6.f_L5));
    af_r.f_A15[1] = (float)(p_P0.f_S6.f_L5);
    af_r.f_A15[2] = (float)(p_P0.f_S6.f_L4);
    af_r.f_A17[0] = (int32_t)(p_P0.f_L0);
    af_r.f_A17[1] = (int32_t)((p_P0.f_S6.f_A2[1]) + (p_P0.f_S6.f_A2[1]));
    af_r.f_A17[2] = (int32_t)((p_P0.f_S6.f_L4) + (3));
    af_r.f_A17[3] = (int32_t)((p_P0.f_S6.f_A2[2]) + (2));
    return af_r;
}
