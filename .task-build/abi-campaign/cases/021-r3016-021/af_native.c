/* AUTO-GENERATED native unit for case r3016-021. */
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
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NO P0/S7/S6/L0 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_L0));
    fprintf(f, "NO P0/S7/S6/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_A2[0]));
    fprintf(f, "NO P0/S7/S6/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_A2[1]));
    fprintf(f, "NO P0/S7/S6/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_A2[2]));
    fprintf(f, "NO P0/S7/S6/L3 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_L3));
    fprintf(f, "NO P0/S7/S6/L4 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_L4));
    fprintf(f, "NO P0/S7/S6/L5 %zu\n", (size_t)offsetof(af_t_S7, f_S6.f_L5));
    fprintf(f, "NO P2/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO RET/S21/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S21, f_A12[0]));
    fprintf(f, "NO RET/S21/A12[1]/L11 %zu\n", (size_t)offsetof(af_t_S21, f_A12[1]));
    fprintf(f, "NO RET/S21/A12[2]/L11 %zu\n", (size_t)offsetof(af_t_S21, f_A12[2]));
    fprintf(f, "NO RET/S21/A12[3]/L11 %zu\n", (size_t)offsetof(af_t_S21, f_A12[3]));
    fprintf(f, "NO RET/S21/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S21, f_A14[0]));
    fprintf(f, "NO RET/S21/A14[1]/L13 %zu\n", (size_t)offsetof(af_t_S21, f_A14[1]));
    fprintf(f, "NO RET/S21/L15 %zu\n", (size_t)offsetof(af_t_S21, f_L15));
    fprintf(f, "NO RET/S21/L16 %zu\n", (size_t)offsetof(af_t_S21, f_L16));
    fprintf(f, "NO RET/S21/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S21, f_A18[0]));
    fprintf(f, "NO RET/S21/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S21, f_A18[1]));
    fprintf(f, "NO RET/S21/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0]));
    fprintf(f, "NO RET/S21/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S21, f_A20[1]));
    fprintf(f, "NO RET/S21/A20[2]/L19 %zu\n", (size_t)offsetof(af_t_S21, f_A20[2]));
    fprintf(f, "NO RET/S21/A20[3]/L19 %zu\n", (size_t)offsetof(af_t_S21, f_A20[3]));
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
    af_r.f_A12[0] = (uint64_t)((p_P1) + (p_P0.f_S6.f_L4));
    af_r.f_A12[1] = (uint64_t)(p_P0.f_S6.f_L4);
    af_r.f_A12[2] = (uint64_t)(p_P0.f_S6.f_L3);
    af_r.f_A12[3] = (uint64_t)((p_P2.f_L9) + (2));
    af_r.f_A14[0] = (double)(p_P2.f_L9);
    af_r.f_A14[1] = (double)((p_P0.f_S6.f_L5) + (2));
    af_r.f_L15 = (uint64_t)(p_P2.f_L9);
    af_r.f_L16 = (double)((p_P0.f_S6.f_A2[1]) + (1));
    af_r.f_A18[0] = (float)(p_P0.f_S6.f_L5);
    af_r.f_A18[1] = (float)((p_P0.f_S6.f_L3) + (3));
    af_r.f_A20[0] = (int32_t)((p_P0.f_S6.f_L5) + (3));
    af_r.f_A20[1] = (int32_t)((p_P2.f_L9) + (p_P0.f_S6.f_L4));
    af_r.f_A20[2] = (int32_t)((p_P0.f_S6.f_L3) + (3));
    af_r.f_A20[3] = (int32_t)(p_P0.f_S6.f_L0);
    return af_r;
}
