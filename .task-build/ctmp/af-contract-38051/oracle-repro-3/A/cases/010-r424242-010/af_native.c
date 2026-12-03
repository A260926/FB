/* AUTO-GENERATED native unit for case r424242-010. */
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
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "NO RET/S17/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S17, f_A8[0]));
    fprintf(f, "NO RET/S17/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S17, f_A8[1]));
    fprintf(f, "NO RET/S17/A8[2]/L7 %zu\n", (size_t)offsetof(af_t_S17, f_A8[2]));
    fprintf(f, "NO RET/S17/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S17, f_A10[0]));
    fprintf(f, "NO RET/S17/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S17, f_A10[1]));
    fprintf(f, "NO RET/S17/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S17, f_A10[2]));
    fprintf(f, "NO RET/S17/L11 %zu\n", (size_t)offsetof(af_t_S17, f_L11));
    fprintf(f, "NO RET/S17/L12 %zu\n", (size_t)offsetof(af_t_S17, f_L12));
    fprintf(f, "NO RET/S17/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S17, f_A14[0]));
    fprintf(f, "NO RET/S17/A14[1]/L13 %zu\n", (size_t)offsetof(af_t_S17, f_A14[1]));
    fprintf(f, "NO RET/S17/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S17, f_A16[0]));
    fprintf(f, "NO RET/S17/A16[1]/L15 %zu\n", (size_t)offsetof(af_t_S17, f_A16[1]));
    fprintf(f, "NO RET/S17/A16[2]/L15 %zu\n", (size_t)offsetof(af_t_S17, f_A16[2]));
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
    af_r.f_A8[0] = (uint64_t)(p_P3);
    af_r.f_A8[1] = (uint64_t)(p_P2);
    af_r.f_A8[2] = (uint64_t)((p_P3) + (p_P5));
    af_r.f_A10[0] = (double)(p_P1);
    af_r.f_A10[1] = (double)((p_P4) + (3));
    af_r.f_A10[2] = (double)((p_P2) + (p_P5));
    af_r.f_L11 = (uint64_t)((p_P2) + (1));
    af_r.f_L12 = (double)(p_P4);
    af_r.f_A14[0] = (float)((p_P0.f_L0) + (p_P5));
    af_r.f_A14[1] = (float)((p_P5) + (2));
    af_r.f_A16[0] = (int32_t)(p_P1);
    af_r.f_A16[1] = (int32_t)(p_P1);
    af_r.f_A16[2] = (int32_t)((p_P1) + (3));
    return af_r;
}
