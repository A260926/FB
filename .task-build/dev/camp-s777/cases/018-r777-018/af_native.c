/* AUTO-GENERATED native unit for case r777-018. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NO P2/S4/L2 %zu\n", (size_t)offsetof(af_t_S4, f_L2));
    fprintf(f, "NO P2/S4/L3 %zu\n", (size_t)offsetof(af_t_S4, f_L3));
    fprintf(f, "NO P3/S15/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S15, f_A6[0]));
    fprintf(f, "NO P3/S15/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S15, f_A6[1]));
    fprintf(f, "NO P3/S15/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S15, f_A6[2]));
    fprintf(f, "NO P3/S15/L7 %zu\n", (size_t)offsetof(af_t_S15, f_L7));
    fprintf(f, "NO P3/S15/L8 %zu\n", (size_t)offsetof(af_t_S15, f_L8));
    fprintf(f, "NO P3/S15/S13/L9 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_L9));
    fprintf(f, "NO P3/S15/S13/L10 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_L10));
    fprintf(f, "NO P3/S15/S13/L11 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_L11));
    fprintf(f, "NO P3/S15/S13/L12 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_L12));
    fprintf(f, "NO P3/S15/L14 %zu\n", (size_t)offsetof(af_t_S15, f_L14));
    fprintf(f, "NO P4/S25/L16 %zu\n", (size_t)offsetof(af_t_S25, f_L16));
    fprintf(f, "NO P4/S25/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S25, f_A18[0]));
    fprintf(f, "NO P4/S25/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S25, f_A18[1]));
    fprintf(f, "NO P4/S25/A23[0]/S22/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A23[0].f_A20[0]));
    fprintf(f, "NO P4/S25/A23[0]/S22/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A23[0].f_L21));
    fprintf(f, "NO P4/S25/A23[1]/S22/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A23[1].f_A20[0]));
    fprintf(f, "NO P4/S25/A23[1]/S22/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A23[1].f_L21));
    fprintf(f, "NO P4/S25/A23[2]/S22/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A23[2].f_A20[0]));
    fprintf(f, "NO P4/S25/A23[2]/S22/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A23[2].f_L21));
    fprintf(f, "NO P4/S25/A23[3]/S22/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A23[3].f_A20[0]));
    fprintf(f, "NO P4/S25/A23[3]/S22/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A23[3].f_L21));
    fprintf(f, "NO P4/S25/L24 %zu\n", (size_t)offsetof(af_t_S25, f_L24));
    fprintf(f, "NO RET/S36/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A27[0]));
    fprintf(f, "NO RET/S36/A27[1]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A27[1]));
    fprintf(f, "NO RET/S36/A27[2]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A27[2]));
    fprintf(f, "NO RET/S36/A27[3]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A27[3]));
    fprintf(f, "NO RET/S36/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S36, f_A29[0]));
    fprintf(f, "NO RET/S36/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S36, f_A29[1]));
    fprintf(f, "NO RET/S36/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S36, f_A29[2]));
    fprintf(f, "NO RET/S36/L30 %zu\n", (size_t)offsetof(af_t_S36, f_L30));
    fprintf(f, "NO RET/S36/L31 %zu\n", (size_t)offsetof(af_t_S36, f_L31));
    fprintf(f, "NO RET/S36/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0]));
    fprintf(f, "NO RET/S36/A33[1]/L32 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1]));
    fprintf(f, "NO RET/S36/A33[2]/L32 %zu\n", (size_t)offsetof(af_t_S36, f_A33[2]));
    fprintf(f, "NO RET/S36/A33[3]/L32 %zu\n", (size_t)offsetof(af_t_S36, f_A33[3]));
    fprintf(f, "NO RET/S36/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[0]));
    fprintf(f, "NO RET/S36/A35[1]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[1]));
    fprintf(f, "NO RET/S36/A35[2]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[2]));
    fprintf(f, "NO RET/S36/A35[3]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[3]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_R_t af_r;
    af_r.f_A27[0] = (uint64_t)(p_P3.f_S13.f_L9);
    af_r.f_A27[1] = (uint64_t)(p_P4.f_A23[3].f_A20[0]);
    af_r.f_A27[2] = (uint64_t)((p_P3.f_L14) + (2));
    af_r.f_A27[3] = (uint64_t)(p_P4.f_A23[0].f_A20[0]);
    af_r.f_A29[0] = (double)((p_P3.f_A6[2]) + (2));
    af_r.f_A29[1] = (double)((p_P4.f_A23[3].f_L21) + (p_P3.f_S13.f_L12));
    af_r.f_A29[2] = (double)((p_P4.f_A23[0].f_A20[0]) + (p_P4.f_A23[2].f_A20[0]));
    af_r.f_L30 = (uint64_t)(p_P4.f_A18[0]);
    af_r.f_L31 = (double)((p_P4.f_L24) + (p_P0));
    af_r.f_A33[0] = (float)((p_P2.f_L2) + (p_P4.f_A23[0].f_A20[0]));
    af_r.f_A33[1] = (float)((p_P4.f_A18[0]) + (2));
    af_r.f_A33[2] = (float)((p_P4.f_A18[1]) + (p_P3.f_A6[2]));
    af_r.f_A33[3] = (float)((p_P4.f_A23[3].f_A20[0]) + (2));
    af_r.f_A35[0] = (int32_t)(p_P3.f_L7);
    af_r.f_A35[1] = (int32_t)((p_P2.f_L3) + (p_P4.f_L24));
    af_r.f_A35[2] = (int32_t)((p_P3.f_A6[1]) + (p_P3.f_S13.f_L10));
    af_r.f_A35[3] = (int32_t)((p_P3.f_S13.f_L10) + (2));
    return af_r;
}
