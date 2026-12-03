/* AUTO-GENERATED native unit for case r3016-025. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S27 %zu %u\n", (size_t)sizeof(af_t_S27), (unsigned)_Alignof(af_t_S27));
    fprintf(f, "NL S3 %zu %u\n", (size_t)sizeof(af_t_S3), (unsigned)_Alignof(af_t_S3));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S37 %zu %u\n", (size_t)sizeof(af_t_S37), (unsigned)_Alignof(af_t_S37));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NO P0/S28/L0 %zu\n", (size_t)offsetof(af_t_S28, f_L0));
    fprintf(f, "NO P0/S28/L1 %zu\n", (size_t)offsetof(af_t_S28, f_L1));
    fprintf(f, "NO P0/S28/S27/S3/L2 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S3.f_L2));
    fprintf(f, "NO P0/S28/S27/L4 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_L4));
    fprintf(f, "NO P0/S28/S27/S11/L5 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S11.f_L5));
    fprintf(f, "NO P0/S28/S27/S11/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S11.f_A7[0]));
    fprintf(f, "NO P0/S28/S27/S11/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S11.f_A7[1]));
    fprintf(f, "NO P0/S28/S27/S11/L8 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S11.f_L8));
    fprintf(f, "NO P0/S28/S27/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S11.f_A10[0]));
    fprintf(f, "NO P0/S28/S27/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S11.f_A10[1]));
    fprintf(f, "NO P0/S28/S27/S11/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S11.f_A10[2]));
    fprintf(f, "NO P0/S28/S27/S19/L12 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S19.f_L12));
    fprintf(f, "NO P0/S28/S27/S19/L13 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S19.f_L13));
    fprintf(f, "NO P0/S28/S27/S19/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S19.f_A15[0]));
    fprintf(f, "NO P0/S28/S27/S19/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S19.f_A15[1]));
    fprintf(f, "NO P0/S28/S27/S19/A15[2]/L14 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S19.f_A15[2]));
    fprintf(f, "NO P0/S28/S27/S19/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S19.f_A17[0]));
    fprintf(f, "NO P0/S28/S27/S19/L18 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S19.f_L18));
    fprintf(f, "NO P0/S28/S27/S26/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S26.f_A21[0]));
    fprintf(f, "NO P0/S28/S27/S26/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S26.f_A21[1]));
    fprintf(f, "NO P0/S28/S27/S26/L22 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S26.f_L22));
    fprintf(f, "NO P0/S28/S27/S26/L23 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S26.f_L23));
    fprintf(f, "NO P0/S28/S27/S26/A25[0]/L24 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S26.f_A25[0]));
    fprintf(f, "NO P0/S28/S27/S26/A25[1]/L24 %zu\n", (size_t)offsetof(af_t_S28, f_S27.f_S26.f_A25[1]));
    fprintf(f, "NO P1/S37/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A30[0]));
    fprintf(f, "NO P1/S37/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A30[1]));
    fprintf(f, "NO P1/S37/A30[2]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A30[2]));
    fprintf(f, "NO P1/S37/L31 %zu\n", (size_t)offsetof(af_t_S37, f_L31));
    fprintf(f, "NO P1/S37/L32 %zu\n", (size_t)offsetof(af_t_S37, f_L32));
    fprintf(f, "NO P1/S37/S35/L33 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_L33));
    fprintf(f, "NO P1/S37/S35/L34 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_L34));
    fprintf(f, "NO P1/S37/L36 %zu\n", (size_t)offsetof(af_t_S37, f_L36));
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
    af_r = (uint64_t)((p_P0.f_L1) + (1));
    return af_r;
}
