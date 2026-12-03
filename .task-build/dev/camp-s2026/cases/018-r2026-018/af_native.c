/* AUTO-GENERATED native unit for case r2026-018. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S2 %zu %u\n", (size_t)sizeof(af_t_S2), (unsigned)_Alignof(af_t_S2));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S32 %zu %u\n", (size_t)sizeof(af_t_S32), (unsigned)_Alignof(af_t_S32));
    fprintf(f, "NO P1/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO P2/S11/L3 %zu\n", (size_t)offsetof(af_t_S11, f_L3));
    fprintf(f, "NO P2/S11/S10/L4 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L4));
    fprintf(f, "NO P2/S11/S10/L5 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L5));
    fprintf(f, "NO P2/S11/S10/L6 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L6));
    fprintf(f, "NO P2/S11/S10/L7 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L7));
    fprintf(f, "NO P2/S11/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[0]));
    fprintf(f, "NO P2/S11/S10/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[1]));
    fprintf(f, "NO P3/S20/S13/L12 %zu\n", (size_t)offsetof(af_t_S20, f_S13.f_L12));
    fprintf(f, "NO P3/S20/S18/L14 %zu\n", (size_t)offsetof(af_t_S20, f_S18.f_L14));
    fprintf(f, "NO P3/S20/S18/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S20, f_S18.f_A16[0]));
    fprintf(f, "NO P3/S20/S18/A16[1]/L15 %zu\n", (size_t)offsetof(af_t_S20, f_S18.f_A16[1]));
    fprintf(f, "NO P3/S20/S18/A16[2]/L15 %zu\n", (size_t)offsetof(af_t_S20, f_S18.f_A16[2]));
    fprintf(f, "NO P3/S20/S18/A16[3]/L15 %zu\n", (size_t)offsetof(af_t_S20, f_S18.f_A16[3]));
    fprintf(f, "NO P3/S20/S18/L17 %zu\n", (size_t)offsetof(af_t_S20, f_S18.f_L17));
    fprintf(f, "NO P3/S20/L19 %zu\n", (size_t)offsetof(af_t_S20, f_L19));
    fprintf(f, "NO P6/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S25, f_A24[0]));
    fprintf(f, "NO P6/S25/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S25, f_A24[1]));
    fprintf(f, "NO P6/S25/A24[2]/L23 %zu\n", (size_t)offsetof(af_t_S25, f_A24[2]));
    fprintf(f, "NO P8/S32/L27 %zu\n", (size_t)offsetof(af_t_S32, f_L27));
    fprintf(f, "NO P8/S32/L28 %zu\n", (size_t)offsetof(af_t_S32, f_L28));
    fprintf(f, "NO P8/S32/L29 %zu\n", (size_t)offsetof(af_t_S32, f_L29));
    fprintf(f, "NO P8/S32/L30 %zu\n", (size_t)offsetof(af_t_S32, f_L30));
    fprintf(f, "NO P8/S32/L31 %zu\n", (size_t)offsetof(af_t_S32, f_L31));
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
af_arg_P8_t af_obs_P8;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_obs_P7 = p_P7;
    af_obs_P8 = p_P8;
    af_R_t af_r;
    af_r = (double)(p_P3.f_S18.f_L14);
    return af_r;
}
