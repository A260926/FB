/* AUTO-GENERATED native unit for case r2026-016. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NO P0/S8/L0 %zu\n", (size_t)offsetof(af_t_S8, f_L0));
    fprintf(f, "NO P0/S8/L1 %zu\n", (size_t)offsetof(af_t_S8, f_L1));
    fprintf(f, "NO P0/S8/L2 %zu\n", (size_t)offsetof(af_t_S8, f_L2));
    fprintf(f, "NO P0/S8/S6/L3 %zu\n", (size_t)offsetof(af_t_S8, f_S6.f_L3));
    fprintf(f, "NO P0/S8/S6/L4 %zu\n", (size_t)offsetof(af_t_S8, f_S6.f_L4));
    fprintf(f, "NO P0/S8/S6/L5 %zu\n", (size_t)offsetof(af_t_S8, f_S6.f_L5));
    fprintf(f, "NO P0/S8/L7 %zu\n", (size_t)offsetof(af_t_S8, f_L7));
    fprintf(f, "NO P1/S18/A16[0]/S15/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A16[0].f_A10[0]));
    fprintf(f, "NO P1/S18/A16[0]/S15/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S18, f_A16[0].f_A12[0]));
    fprintf(f, "NO P1/S18/A16[0]/S15/L13 %zu\n", (size_t)offsetof(af_t_S18, f_A16[0].f_L13));
    fprintf(f, "NO P1/S18/A16[0]/S15/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A16[0].f_L14));
    fprintf(f, "NO P1/S18/A16[1]/S15/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A16[1].f_A10[0]));
    fprintf(f, "NO P1/S18/A16[1]/S15/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S18, f_A16[1].f_A12[0]));
    fprintf(f, "NO P1/S18/A16[1]/S15/L13 %zu\n", (size_t)offsetof(af_t_S18, f_A16[1].f_L13));
    fprintf(f, "NO P1/S18/A16[1]/S15/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A16[1].f_L14));
    fprintf(f, "NO P1/S18/A16[2]/S15/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A16[2].f_A10[0]));
    fprintf(f, "NO P1/S18/A16[2]/S15/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S18, f_A16[2].f_A12[0]));
    fprintf(f, "NO P1/S18/A16[2]/S15/L13 %zu\n", (size_t)offsetof(af_t_S18, f_A16[2].f_L13));
    fprintf(f, "NO P1/S18/A16[2]/S15/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A16[2].f_L14));
    fprintf(f, "NO P1/S18/L17 %zu\n", (size_t)offsetof(af_t_S18, f_L17));
    fprintf(f, "NO RET/S30/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S30, f_A21[0]));
    fprintf(f, "NO RET/S30/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S30, f_A21[1]));
    fprintf(f, "NO RET/S30/A21[2]/L20 %zu\n", (size_t)offsetof(af_t_S30, f_A21[2]));
    fprintf(f, "NO RET/S30/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S30, f_A23[0]));
    fprintf(f, "NO RET/S30/A23[1]/L22 %zu\n", (size_t)offsetof(af_t_S30, f_A23[1]));
    fprintf(f, "NO RET/S30/L24 %zu\n", (size_t)offsetof(af_t_S30, f_L24));
    fprintf(f, "NO RET/S30/L25 %zu\n", (size_t)offsetof(af_t_S30, f_L25));
    fprintf(f, "NO RET/S30/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S30, f_A27[0]));
    fprintf(f, "NO RET/S30/A27[1]/L26 %zu\n", (size_t)offsetof(af_t_S30, f_A27[1]));
    fprintf(f, "NO RET/S30/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[0]));
    fprintf(f, "NO RET/S30/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[1]));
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
    af_r.f_A21[0] = (uint64_t)(p_P0.f_L2);
    af_r.f_A21[1] = (uint64_t)((p_P0.f_L7) + (1));
    af_r.f_A21[2] = (uint64_t)(p_P0.f_S6.f_L3);
    af_r.f_A23[0] = (double)(p_P1.f_A16[2].f_L13);
    af_r.f_A23[1] = (double)((p_P1.f_A16[0].f_L13) + (p_P1.f_A16[0].f_L14));
    af_r.f_L24 = (uint64_t)((p_P1.f_A16[1].f_A12[0]) + (1));
    af_r.f_L25 = (double)(p_P0.f_S6.f_L5);
    af_r.f_A27[0] = (float)((p_P1.f_A16[2].f_L13) + (3));
    af_r.f_A27[1] = (float)((p_P0.f_S6.f_L5) + (p_P1.f_A16[1].f_A10[0]));
    af_r.f_A29[0] = (int32_t)((p_P1.f_A16[1].f_A12[0]) + (p_P1.f_A16[1].f_A12[0]));
    af_r.f_A29[1] = (int32_t)(p_P1.f_A16[2].f_L13);
    return af_r;
}
