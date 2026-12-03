/* AUTO-GENERATED native unit for case r3016-014. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S29 %zu %u\n", (size_t)sizeof(af_t_S29), (unsigned)_Alignof(af_t_S29));
    fprintf(f, "NO P1/S18/A6[0]/S5/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S18, f_A6[0].f_A2[0]));
    fprintf(f, "NO P1/S18/A6[0]/S5/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S18, f_A6[0].f_A2[1]));
    fprintf(f, "NO P1/S18/A6[0]/S5/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S18, f_A6[0].f_A4[0]));
    fprintf(f, "NO P1/S18/A6[0]/S5/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S18, f_A6[0].f_A4[1]));
    fprintf(f, "NO P1/S18/L7 %zu\n", (size_t)offsetof(af_t_S18, f_L7));
    fprintf(f, "NO P1/S18/S16/L8 %zu\n", (size_t)offsetof(af_t_S18, f_S16.f_L8));
    fprintf(f, "NO P1/S18/S16/L9 %zu\n", (size_t)offsetof(af_t_S18, f_S16.f_L9));
    fprintf(f, "NO P1/S18/S16/S12/L10 %zu\n", (size_t)offsetof(af_t_S18, f_S16.f_S12.f_L10));
    fprintf(f, "NO P1/S18/S16/S12/L11 %zu\n", (size_t)offsetof(af_t_S18, f_S16.f_S12.f_L11));
    fprintf(f, "NO P1/S18/S16/S15/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S18, f_S16.f_S15.f_A14[0]));
    fprintf(f, "NO P1/S18/L17 %zu\n", (size_t)offsetof(af_t_S18, f_L17));
    fprintf(f, "NO P3/S23/L20 %zu\n", (size_t)offsetof(af_t_S23, f_L20));
    fprintf(f, "NO P3/S23/L21 %zu\n", (size_t)offsetof(af_t_S23, f_L21));
    fprintf(f, "NO P3/S23/L22 %zu\n", (size_t)offsetof(af_t_S23, f_L22));
    fprintf(f, "NO P5/S33/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S33, f_A26[0]));
    fprintf(f, "NO P5/S33/A26[1]/L25 %zu\n", (size_t)offsetof(af_t_S33, f_A26[1]));
    fprintf(f, "NO P5/S33/A30[0]/S29/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A30[0].f_L27));
    fprintf(f, "NO P5/S33/A30[0]/S29/L28 %zu\n", (size_t)offsetof(af_t_S33, f_A30[0].f_L28));
    fprintf(f, "NO P5/S33/A30[1]/S29/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A30[1].f_L27));
    fprintf(f, "NO P5/S33/A30[1]/S29/L28 %zu\n", (size_t)offsetof(af_t_S33, f_A30[1].f_L28));
    fprintf(f, "NO P5/S33/A30[2]/S29/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A30[2].f_L27));
    fprintf(f, "NO P5/S33/A30[2]/S29/L28 %zu\n", (size_t)offsetof(af_t_S33, f_A30[2].f_L28));
    fprintf(f, "NO P5/S33/A30[3]/S29/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A30[3].f_L27));
    fprintf(f, "NO P5/S33/A30[3]/S29/L28 %zu\n", (size_t)offsetof(af_t_S33, f_A30[3].f_L28));
    fprintf(f, "NO P5/S33/L31 %zu\n", (size_t)offsetof(af_t_S33, f_L31));
    fprintf(f, "NO P5/S33/L32 %zu\n", (size_t)offsetof(af_t_S33, f_L32));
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
    af_r = (uint16_t)((p_P1.f_A6[0].f_A2[1]) + (p_P1.f_S16.f_S12.f_L11));
    return af_r;
}
