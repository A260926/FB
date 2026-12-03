/* AUTO-GENERATED native unit for case r2026-011. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S9 %zu %u\n", (size_t)sizeof(af_t_S9), (unsigned)_Alignof(af_t_S9));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S37 %zu %u\n", (size_t)sizeof(af_t_S37), (unsigned)_Alignof(af_t_S37));
    fprintf(f, "NO P1/S15/A10[0]/S9/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_A2[0]));
    fprintf(f, "NO P1/S15/A10[0]/S9/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_A2[1]));
    fprintf(f, "NO P1/S15/A10[0]/S9/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_A2[2]));
    fprintf(f, "NO P1/S15/A10[0]/S9/A2[3]/L1 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_A2[3]));
    fprintf(f, "NO P1/S15/A10[0]/S9/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_A4[0]));
    fprintf(f, "NO P1/S15/A10[0]/S9/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_A4[1]));
    fprintf(f, "NO P1/S15/A10[0]/S9/L5 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_L5));
    fprintf(f, "NO P1/S15/A10[0]/S9/L6 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_L6));
    fprintf(f, "NO P1/S15/A10[0]/S9/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0].f_A8[0]));
    fprintf(f, "NO P1/S15/L11 %zu\n", (size_t)offsetof(af_t_S15, f_L11));
    fprintf(f, "NO P1/S15/L12 %zu\n", (size_t)offsetof(af_t_S15, f_L12));
    fprintf(f, "NO P1/S15/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S15, f_A14[0]));
    fprintf(f, "NO P2/S30/S23/S17/L16 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_S17.f_L16));
    fprintf(f, "NO P2/S30/S23/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_A19[0]));
    fprintf(f, "NO P2/S30/S23/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_A19[1]));
    fprintf(f, "NO P2/S30/S23/A19[2]/L18 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_A19[2]));
    fprintf(f, "NO P2/S30/S23/A19[3]/L18 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_A19[3]));
    fprintf(f, "NO P2/S30/S23/L20 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_L20));
    fprintf(f, "NO P2/S30/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_A22[0]));
    fprintf(f, "NO P2/S30/S23/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_A22[1]));
    fprintf(f, "NO P2/S30/S23/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S30, f_S23.f_A22[2]));
    fprintf(f, "NO P2/S30/L24 %zu\n", (size_t)offsetof(af_t_S30, f_L24));
    fprintf(f, "NO P2/S30/L25 %zu\n", (size_t)offsetof(af_t_S30, f_L25));
    fprintf(f, "NO P2/S30/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S30, f_A27[0]));
    fprintf(f, "NO P2/S30/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[0]));
    fprintf(f, "NO P2/S30/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[1]));
    fprintf(f, "NO P2/S30/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[2]));
    fprintf(f, "NO P2/S30/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[3]));
    fprintf(f, "NO P3/S33/L31 %zu\n", (size_t)offsetof(af_t_S33, f_L31));
    fprintf(f, "NO P3/S33/L32 %zu\n", (size_t)offsetof(af_t_S33, f_L32));
    fprintf(f, "NO RET/S42/L34 %zu\n", (size_t)offsetof(af_t_S42, f_L34));
    fprintf(f, "NO RET/S42/S37/L35 %zu\n", (size_t)offsetof(af_t_S42, f_S37.f_L35));
    fprintf(f, "NO RET/S42/S37/L36 %zu\n", (size_t)offsetof(af_t_S42, f_S37.f_L36));
    fprintf(f, "NO RET/S42/L38 %zu\n", (size_t)offsetof(af_t_S42, f_L38));
    fprintf(f, "NO RET/S42/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S42, f_A40[0]));
    fprintf(f, "NO RET/S42/A40[1]/L39 %zu\n", (size_t)offsetof(af_t_S42, f_A40[1]));
    fprintf(f, "NO RET/S42/A40[2]/L39 %zu\n", (size_t)offsetof(af_t_S42, f_A40[2]));
    fprintf(f, "NO RET/S42/L41 %zu\n", (size_t)offsetof(af_t_S42, f_L41));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_R_t af_r;
    af_r.f_L34 = (int32_t)((p_P1.f_A10[0].f_A4[0]) + (p_P2.f_S23.f_A19[3]));
    af_r.f_S37.f_L35 = (float)(p_P2.f_A29[3]);
    af_r.f_S37.f_L36 = (int32_t)(p_P3.f_L32);
    af_r.f_L38 = (uint16_t)((p_P2.f_L25) + (3));
    af_r.f_A40[0] = (uint16_t)((p_P1.f_A10[0].f_A4[1]) + (3));
    af_r.f_A40[1] = (uint16_t)((p_P2.f_A29[0]) + (p_P3.f_L31));
    af_r.f_A40[2] = (uint16_t)((p_P2.f_S23.f_A19[1]) + (2));
    af_r.f_L41 = (float)(p_P3.f_L32);
    return af_r;
}
