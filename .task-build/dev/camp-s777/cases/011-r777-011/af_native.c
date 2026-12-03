/* AUTO-GENERATED native unit for case r777-011. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S1 %zu %u\n", (size_t)sizeof(af_t_S1), (unsigned)_Alignof(af_t_S1));
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "NO P1/S7/L2 %zu\n", (size_t)offsetof(af_t_S7, f_L2));
    fprintf(f, "NO P1/S7/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S7, f_A4[0]));
    fprintf(f, "NO P1/S7/L5 %zu\n", (size_t)offsetof(af_t_S7, f_L5));
    fprintf(f, "NO P1/S7/L6 %zu\n", (size_t)offsetof(af_t_S7, f_L6));
    fprintf(f, "NO RET/S18/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A9[0]));
    fprintf(f, "NO RET/S18/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A9[1]));
    fprintf(f, "NO RET/S18/A9[2]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A9[2]));
    fprintf(f, "NO RET/S18/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0]));
    fprintf(f, "NO RET/S18/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1]));
    fprintf(f, "NO RET/S18/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S18, f_A11[2]));
    fprintf(f, "NO RET/S18/L12 %zu\n", (size_t)offsetof(af_t_S18, f_L12));
    fprintf(f, "NO RET/S18/L13 %zu\n", (size_t)offsetof(af_t_S18, f_L13));
    fprintf(f, "NO RET/S18/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A15[0]));
    fprintf(f, "NO RET/S18/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A15[1]));
    fprintf(f, "NO RET/S18/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0]));
    fprintf(f, "NO RET/S18/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[1]));
    fprintf(f, "NO RET/S18/A17[2]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[2]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_A9[0] = (uint64_t)(p_P1.f_L6);
    af_r.f_A9[1] = (uint64_t)(p_P1.f_L2);
    af_r.f_A9[2] = (uint64_t)(p_P0.f_L0);
    af_r.f_A11[0] = (double)((p_P1.f_L5) + (p_P1.f_L5));
    af_r.f_A11[1] = (double)((p_P1.f_A4[0]) + (2));
    af_r.f_A11[2] = (double)(p_P1.f_A4[0]);
    af_r.f_L12 = (uint64_t)((p_P0.f_L0) + (2));
    af_r.f_L13 = (double)(p_P1.f_A4[0]);
    af_r.f_A15[0] = (float)((p_P0.f_L0) + (p_P1.f_L2));
    af_r.f_A15[1] = (float)(p_P1.f_A4[0]);
    af_r.f_A17[0] = (int32_t)((p_P1.f_L6) + (2));
    af_r.f_A17[1] = (int32_t)((p_P1.f_L6) + (1));
    af_r.f_A17[2] = (int32_t)((p_P1.f_L2) + (1));
    return af_r;
}
