/* AUTO-GENERATED native unit for case r12345-023. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S3 %zu %u\n", (size_t)sizeof(af_t_S3), (unsigned)_Alignof(af_t_S3));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NO P1/S3/L1 %zu\n", (size_t)offsetof(af_t_S3, f_L1));
    fprintf(f, "NO P1/S3/L2 %zu\n", (size_t)offsetof(af_t_S3, f_L2));
    fprintf(f, "NO P3/S18/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S18, f_A6[0]));
    fprintf(f, "NO P3/S18/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S18, f_A8[0]));
    fprintf(f, "NO P3/S18/A14[0]/S13/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[0].f_A10[0]));
    fprintf(f, "NO P3/S18/A14[0]/S13/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[0].f_A10[1]));
    fprintf(f, "NO P3/S18/A14[0]/S13/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[0].f_A10[2]));
    fprintf(f, "NO P3/S18/A14[0]/S13/L11 %zu\n", (size_t)offsetof(af_t_S18, f_A14[0].f_L11));
    fprintf(f, "NO P3/S18/A14[0]/S13/L12 %zu\n", (size_t)offsetof(af_t_S18, f_A14[0].f_L12));
    fprintf(f, "NO P3/S18/A14[1]/S13/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[1].f_A10[0]));
    fprintf(f, "NO P3/S18/A14[1]/S13/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[1].f_A10[1]));
    fprintf(f, "NO P3/S18/A14[1]/S13/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[1].f_A10[2]));
    fprintf(f, "NO P3/S18/A14[1]/S13/L11 %zu\n", (size_t)offsetof(af_t_S18, f_A14[1].f_L11));
    fprintf(f, "NO P3/S18/A14[1]/S13/L12 %zu\n", (size_t)offsetof(af_t_S18, f_A14[1].f_L12));
    fprintf(f, "NO P3/S18/A14[2]/S13/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[2].f_A10[0]));
    fprintf(f, "NO P3/S18/A14[2]/S13/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[2].f_A10[1]));
    fprintf(f, "NO P3/S18/A14[2]/S13/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[2].f_A10[2]));
    fprintf(f, "NO P3/S18/A14[2]/S13/L11 %zu\n", (size_t)offsetof(af_t_S18, f_A14[2].f_L11));
    fprintf(f, "NO P3/S18/A14[2]/S13/L12 %zu\n", (size_t)offsetof(af_t_S18, f_A14[2].f_L12));
    fprintf(f, "NO P3/S18/A14[3]/S13/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[3].f_A10[0]));
    fprintf(f, "NO P3/S18/A14[3]/S13/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[3].f_A10[1]));
    fprintf(f, "NO P3/S18/A14[3]/S13/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_A14[3].f_A10[2]));
    fprintf(f, "NO P3/S18/A14[3]/S13/L11 %zu\n", (size_t)offsetof(af_t_S18, f_A14[3].f_L11));
    fprintf(f, "NO P3/S18/A14[3]/S13/L12 %zu\n", (size_t)offsetof(af_t_S18, f_A14[3].f_L12));
    fprintf(f, "NO P3/S18/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S18, f_A16[0]));
    fprintf(f, "NO P3/S18/L17 %zu\n", (size_t)offsetof(af_t_S18, f_L17));
    fprintf(f, "NO P5/S22/L20 %zu\n", (size_t)offsetof(af_t_S22, f_L20));
    fprintf(f, "NO P5/S22/L21 %zu\n", (size_t)offsetof(af_t_S22, f_L21));
    fprintf(f, "NO RET/S34/A25[0]/L24 %zu\n", (size_t)offsetof(af_t_S34, f_A25[0]));
    fprintf(f, "NO RET/S34/A25[1]/L24 %zu\n", (size_t)offsetof(af_t_S34, f_A25[1]));
    fprintf(f, "NO RET/S34/A25[2]/L24 %zu\n", (size_t)offsetof(af_t_S34, f_A25[2]));
    fprintf(f, "NO RET/S34/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S34, f_A27[0]));
    fprintf(f, "NO RET/S34/A27[1]/L26 %zu\n", (size_t)offsetof(af_t_S34, f_A27[1]));
    fprintf(f, "NO RET/S34/L28 %zu\n", (size_t)offsetof(af_t_S34, f_L28));
    fprintf(f, "NO RET/S34/L29 %zu\n", (size_t)offsetof(af_t_S34, f_L29));
    fprintf(f, "NO RET/S34/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S34, f_A31[0]));
    fprintf(f, "NO RET/S34/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S34, f_A31[1]));
    fprintf(f, "NO RET/S34/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S34, f_A31[2]));
    fprintf(f, "NO RET/S34/A31[3]/L30 %zu\n", (size_t)offsetof(af_t_S34, f_A31[3]));
    fprintf(f, "NO RET/S34/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S34, f_A33[0]));
    fprintf(f, "NO RET/S34/A33[1]/L32 %zu\n", (size_t)offsetof(af_t_S34, f_A33[1]));
    fprintf(f, "NO RET/S34/A33[2]/L32 %zu\n", (size_t)offsetof(af_t_S34, f_A33[2]));
    fprintf(f, "NO RET/S34/A33[3]/L32 %zu\n", (size_t)offsetof(af_t_S34, f_A33[3]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;
af_arg_P6_t af_obs_P6;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_R_t af_r;
    af_r.f_A25[0] = (uint64_t)(p_P3.f_A14[1].f_A10[1]);
    af_r.f_A25[1] = (uint64_t)(p_P3.f_A14[0].f_A10[2]);
    af_r.f_A25[2] = (uint64_t)((p_P3.f_A14[3].f_A10[2]) + (p_P3.f_A14[2].f_A10[1]));
    af_r.f_A27[0] = (double)(p_P3.f_A14[3].f_A10[0]);
    af_r.f_A27[1] = (double)((p_P3.f_A16[0]) + (2));
    af_r.f_L28 = (uint64_t)((p_P2) + (p_P6));
    af_r.f_L29 = (double)(p_P3.f_A14[2].f_A10[0]);
    af_r.f_A31[0] = (float)(p_P3.f_A14[3].f_L11);
    af_r.f_A31[1] = (float)((p_P6) + (1));
    af_r.f_A31[2] = (float)(p_P3.f_A14[1].f_A10[0]);
    af_r.f_A31[3] = (float)(p_P6);
    af_r.f_A33[0] = (int32_t)((p_P3.f_A14[0].f_A10[2]) + (p_P3.f_A14[3].f_A10[2]));
    af_r.f_A33[1] = (int32_t)((p_P3.f_A14[0].f_A10[1]) + (3));
    af_r.f_A33[2] = (int32_t)((p_P3.f_A14[2].f_A10[2]) + (3));
    af_r.f_A33[3] = (int32_t)(p_P3.f_A14[1].f_L11);
    return af_r;
}
