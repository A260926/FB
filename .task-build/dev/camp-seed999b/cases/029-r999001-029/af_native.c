/* AUTO-GENERATED native unit for case r999001-029. */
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
    fprintf(f, "NL S3 %zu %u\n", (size_t)sizeof(af_t_S3), (unsigned)_Alignof(af_t_S3));
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "NO P1/S3/L2 %zu\n", (size_t)offsetof(af_t_S3, f_L2));
    fprintf(f, "NO P2/S5/L4 %zu\n", (size_t)offsetof(af_t_S5, f_L4));
    fprintf(f, "NO P6/S20/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_A10[0]));
    fprintf(f, "NO P6/S20/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_A10[1]));
    fprintf(f, "NO P6/S20/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S20, f_A10[2]));
    fprintf(f, "NO P6/S20/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S20, f_A12[0]));
    fprintf(f, "NO P6/S20/A12[1]/L11 %zu\n", (size_t)offsetof(af_t_S20, f_A12[1]));
    fprintf(f, "NO P6/S20/A12[2]/L11 %zu\n", (size_t)offsetof(af_t_S20, f_A12[2]));
    fprintf(f, "NO P6/S20/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S20, f_A14[0]));
    fprintf(f, "NO P6/S20/A14[1]/L13 %zu\n", (size_t)offsetof(af_t_S20, f_A14[1]));
    fprintf(f, "NO P6/S20/S17/L15 %zu\n", (size_t)offsetof(af_t_S20, f_S17.f_L15));
    fprintf(f, "NO P6/S20/S17/L16 %zu\n", (size_t)offsetof(af_t_S20, f_S17.f_L16));
    fprintf(f, "NO P6/S20/S19/L18 %zu\n", (size_t)offsetof(af_t_S20, f_S19.f_L18));
    fprintf(f, "NO P7/S36/L21 %zu\n", (size_t)offsetof(af_t_S36, f_L21));
    fprintf(f, "NO P7/S36/S34/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_A23[0]));
    fprintf(f, "NO P7/S36/S34/L24 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_L24));
    fprintf(f, "NO P7/S36/S34/L25 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_L25));
    fprintf(f, "NO P7/S36/S34/L26 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_L26));
    fprintf(f, "NO P7/S36/S34/S33/L27 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_S33.f_L27));
    fprintf(f, "NO P7/S36/S34/S33/L28 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_S33.f_L28));
    fprintf(f, "NO P7/S36/S34/S33/L29 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_S33.f_L29));
    fprintf(f, "NO P7/S36/S34/S33/L30 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_S33.f_L30));
    fprintf(f, "NO P7/S36/S34/S33/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S36, f_S34.f_S33.f_A32[0]));
    fprintf(f, "NO P7/S36/L35 %zu\n", (size_t)offsetof(af_t_S36, f_L35));
    fprintf(f, "NO RET/S42/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S42, f_A38[0]));
    fprintf(f, "NO RET/S42/A38[1]/L37 %zu\n", (size_t)offsetof(af_t_S42, f_A38[1]));
    fprintf(f, "NO RET/S42/A38[2]/L37 %zu\n", (size_t)offsetof(af_t_S42, f_A38[2]));
    fprintf(f, "NO RET/S42/L39 %zu\n", (size_t)offsetof(af_t_S42, f_L39));
    fprintf(f, "NO RET/S42/L40 %zu\n", (size_t)offsetof(af_t_S42, f_L40));
    fprintf(f, "NO RET/S42/L41 %zu\n", (size_t)offsetof(af_t_S42, f_L41));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;
af_arg_P6_t af_obs_P6;
af_arg_P7_t af_obs_P7;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_obs_P7 = p_P7;
    af_R_t af_r;
    af_r.f_A38[0] = (uint16_t)((p_P6.f_S17.f_L16) + (1));
    af_r.f_A38[1] = (uint16_t)(p_P7.f_S34.f_S33.f_L28);
    af_r.f_A38[2] = (uint16_t)((p_P7.f_S34.f_S33.f_L30) + (p_P2.f_L4));
    af_r.f_L39 = (uint16_t)(p_P6.f_S17.f_L15);
    af_r.f_L40 = (uint16_t)((p_P7.f_L21) + (p_P6.f_S19.f_L18));
    af_r.f_L41 = (int8_t)((p_P6.f_A10[0]) + (p_P7.f_S34.f_L25));
    return af_r;
}
