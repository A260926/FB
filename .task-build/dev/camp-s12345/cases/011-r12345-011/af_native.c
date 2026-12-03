/* AUTO-GENERATED native unit for case r12345-011. */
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
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NO P0/S3/L0 %zu\n", (size_t)offsetof(af_t_S3, f_L0));
    fprintf(f, "NO P0/S3/L1 %zu\n", (size_t)offsetof(af_t_S3, f_L1));
    fprintf(f, "NO P0/S3/L2 %zu\n", (size_t)offsetof(af_t_S3, f_L2));
    fprintf(f, "NO P1/S13/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S13, f_A5[0]));
    fprintf(f, "NO P1/S13/A5[1]/L4 %zu\n", (size_t)offsetof(af_t_S13, f_A5[1]));
    fprintf(f, "NO P1/S13/A5[2]/L4 %zu\n", (size_t)offsetof(af_t_S13, f_A5[2]));
    fprintf(f, "NO P1/S13/A5[3]/L4 %zu\n", (size_t)offsetof(af_t_S13, f_A5[3]));
    fprintf(f, "NO P1/S13/S12/L6 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_L6));
    fprintf(f, "NO P1/S13/S12/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_A8[0]));
    fprintf(f, "NO P1/S13/S12/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_A8[1]));
    fprintf(f, "NO P1/S13/S12/A8[2]/L7 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_A8[2]));
    fprintf(f, "NO P1/S13/S12/A8[3]/L7 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_A8[3]));
    fprintf(f, "NO P1/S13/S12/L9 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_L9));
    fprintf(f, "NO P1/S13/S12/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_A11[0]));
    fprintf(f, "NO P1/S13/S12/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_A11[1]));
    fprintf(f, "NO P2/S21/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A15[0]));
    fprintf(f, "NO P2/S21/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A15[1]));
    fprintf(f, "NO P2/S21/A15[2]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A15[2]));
    fprintf(f, "NO P2/S21/A15[3]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A15[3]));
    fprintf(f, "NO P2/S21/L16 %zu\n", (size_t)offsetof(af_t_S21, f_L16));
    fprintf(f, "NO P2/S21/S18/L17 %zu\n", (size_t)offsetof(af_t_S21, f_S18.f_L17));
    fprintf(f, "NO P2/S21/L19 %zu\n", (size_t)offsetof(af_t_S21, f_L19));
    fprintf(f, "NO P2/S21/L20 %zu\n", (size_t)offsetof(af_t_S21, f_L20));
    fprintf(f, "NO P3/S23/L22 %zu\n", (size_t)offsetof(af_t_S23, f_L22));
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
    af_r = (double)(p_P2.f_A15[3]);
    return af_r;
}
