/* AUTO-GENERATED native unit for case r777-021. */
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
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S27 %zu %u\n", (size_t)sizeof(af_t_S27), (unsigned)_Alignof(af_t_S27));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NO P0/S3/L0 %zu\n", (size_t)offsetof(af_t_S3, f_L0));
    fprintf(f, "NO P0/S3/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S3, f_A2[0]));
    fprintf(f, "NO P0/S3/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S3, f_A2[1]));
    fprintf(f, "NO P0/S3/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S3, f_A2[2]));
    fprintf(f, "NO P0/S3/A2[3]/L1 %zu\n", (size_t)offsetof(af_t_S3, f_A2[3]));
    fprintf(f, "NO P1/S6/L4 %zu\n", (size_t)offsetof(af_t_S6, f_L4));
    fprintf(f, "NO P1/S6/L5 %zu\n", (size_t)offsetof(af_t_S6, f_L5));
    fprintf(f, "NO P2/S14/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S14, f_A8[0]));
    fprintf(f, "NO P2/S14/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S14, f_A10[0]));
    fprintf(f, "NO P2/S14/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S14, f_A10[1]));
    fprintf(f, "NO P2/S14/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S14, f_A10[2]));
    fprintf(f, "NO P2/S14/A10[3]/L9 %zu\n", (size_t)offsetof(af_t_S14, f_A10[3]));
    fprintf(f, "NO P2/S14/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S14, f_A12[0]));
    fprintf(f, "NO P2/S14/A12[1]/L11 %zu\n", (size_t)offsetof(af_t_S14, f_A12[1]));
    fprintf(f, "NO P2/S14/A12[2]/L11 %zu\n", (size_t)offsetof(af_t_S14, f_A12[2]));
    fprintf(f, "NO P2/S14/A12[3]/L11 %zu\n", (size_t)offsetof(af_t_S14, f_A12[3]));
    fprintf(f, "NO P2/S14/L13 %zu\n", (size_t)offsetof(af_t_S14, f_L13));
    fprintf(f, "NO P3/S27/L15 %zu\n", (size_t)offsetof(af_t_S27, f_L15));
    fprintf(f, "NO P3/S27/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S27, f_A17[0]));
    fprintf(f, "NO P3/S27/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S27, f_A17[1]));
    fprintf(f, "NO P3/S27/A17[2]/L16 %zu\n", (size_t)offsetof(af_t_S27, f_A17[2]));
    fprintf(f, "NO P3/S27/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S27, f_A19[0]));
    fprintf(f, "NO P3/S27/S26/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S27, f_S26.f_A21[0]));
    fprintf(f, "NO P3/S27/S26/L22 %zu\n", (size_t)offsetof(af_t_S27, f_S26.f_L22));
    fprintf(f, "NO P3/S27/S26/L23 %zu\n", (size_t)offsetof(af_t_S27, f_S26.f_L23));
    fprintf(f, "NO P3/S27/S26/L24 %zu\n", (size_t)offsetof(af_t_S27, f_S26.f_L24));
    fprintf(f, "NO P3/S27/S26/L25 %zu\n", (size_t)offsetof(af_t_S27, f_S26.f_L25));
    fprintf(f, "NO P4/S31/L28 %zu\n", (size_t)offsetof(af_t_S31, f_L28));
    fprintf(f, "NO P4/S31/L29 %zu\n", (size_t)offsetof(af_t_S31, f_L29));
    fprintf(f, "NO P4/S31/L30 %zu\n", (size_t)offsetof(af_t_S31, f_L30));
    fprintf(f, "NO RET/S43/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S43, f_A34[0]));
    fprintf(f, "NO RET/S43/A34[1]/L33 %zu\n", (size_t)offsetof(af_t_S43, f_A34[1]));
    fprintf(f, "NO RET/S43/A34[2]/L33 %zu\n", (size_t)offsetof(af_t_S43, f_A34[2]));
    fprintf(f, "NO RET/S43/A36[0]/L35 %zu\n", (size_t)offsetof(af_t_S43, f_A36[0]));
    fprintf(f, "NO RET/S43/A36[1]/L35 %zu\n", (size_t)offsetof(af_t_S43, f_A36[1]));
    fprintf(f, "NO RET/S43/A36[2]/L35 %zu\n", (size_t)offsetof(af_t_S43, f_A36[2]));
    fprintf(f, "NO RET/S43/L37 %zu\n", (size_t)offsetof(af_t_S43, f_L37));
    fprintf(f, "NO RET/S43/L38 %zu\n", (size_t)offsetof(af_t_S43, f_L38));
    fprintf(f, "NO RET/S43/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S43, f_A40[0]));
    fprintf(f, "NO RET/S43/A40[1]/L39 %zu\n", (size_t)offsetof(af_t_S43, f_A40[1]));
    fprintf(f, "NO RET/S43/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S43, f_A42[0]));
    fprintf(f, "NO RET/S43/A42[1]/L41 %zu\n", (size_t)offsetof(af_t_S43, f_A42[1]));
    fprintf(f, "NO RET/S43/A42[2]/L41 %zu\n", (size_t)offsetof(af_t_S43, f_A42[2]));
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
    af_r.f_A34[0] = (uint64_t)((p_P3.f_A17[0]) + (p_P2.f_A10[3]));
    af_r.f_A34[1] = (uint64_t)((p_P3.f_S26.f_A21[0]) + (2));
    af_r.f_A34[2] = (uint64_t)((p_P0.f_A2[3]) + (1));
    af_r.f_A36[0] = (double)((p_P2.f_A10[2]) + (1));
    af_r.f_A36[1] = (double)(p_P2.f_A12[1]);
    af_r.f_A36[2] = (double)((p_P1.f_L5) + (3));
    af_r.f_L37 = (uint64_t)((p_P2.f_L13) + (1));
    af_r.f_L38 = (double)(p_P3.f_L15);
    af_r.f_A40[0] = (float)(p_P2.f_A10[2]);
    af_r.f_A40[1] = (float)((p_P2.f_A10[2]) + (p_P3.f_A17[1]));
    af_r.f_A42[0] = (int32_t)((p_P2.f_L13) + (p_P2.f_A10[3]));
    af_r.f_A42[1] = (int32_t)(p_P0.f_A2[2]);
    af_r.f_A42[2] = (int32_t)((p_P3.f_S26.f_A21[0]) + (p_P0.f_A2[2]));
    return af_r;
}
