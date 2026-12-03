/* AUTO-GENERATED native unit for case r999001-030. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S50 %zu %u\n", (size_t)sizeof(af_t_S50), (unsigned)_Alignof(af_t_S50));
    fprintf(f, "NL S56 %zu %u\n", (size_t)sizeof(af_t_S56), (unsigned)_Alignof(af_t_S56));
    fprintf(f, "NL S58 %zu %u\n", (size_t)sizeof(af_t_S58), (unsigned)_Alignof(af_t_S58));
    fprintf(f, "NO P0/S17/L0 %zu\n", (size_t)offsetof(af_t_S17, f_L0));
    fprintf(f, "NO P0/S17/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S17, f_A2[0]));
    fprintf(f, "NO P0/S17/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S17, f_A2[1]));
    fprintf(f, "NO P0/S17/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S17, f_A2[2]));
    fprintf(f, "NO P0/S17/A2[3]/L1 %zu\n", (size_t)offsetof(af_t_S17, f_A2[3]));
    fprintf(f, "NO P0/S17/L3 %zu\n", (size_t)offsetof(af_t_S17, f_L3));
    fprintf(f, "NO P0/S17/S16/S11/L4 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_S11.f_L4));
    fprintf(f, "NO P0/S17/S16/S11/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_S11.f_A6[0]));
    fprintf(f, "NO P0/S17/S16/S11/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_S11.f_A6[1]));
    fprintf(f, "NO P0/S17/S16/S11/L7 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_S11.f_L7));
    fprintf(f, "NO P0/S17/S16/S11/L8 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_S11.f_L8));
    fprintf(f, "NO P0/S17/S16/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_S11.f_A10[0]));
    fprintf(f, "NO P0/S17/S16/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_S11.f_A10[1]));
    fprintf(f, "NO P0/S17/S16/L12 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_L12));
    fprintf(f, "NO P0/S17/S16/L13 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_L13));
    fprintf(f, "NO P0/S17/S16/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_A15[0]));
    fprintf(f, "NO P0/S17/S16/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_A15[1]));
    fprintf(f, "NO P0/S17/S16/A15[2]/L14 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_A15[2]));
    fprintf(f, "NO P0/S17/S16/A15[3]/L14 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_A15[3]));
    fprintf(f, "NO P2/S25/A24[0]/S23/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[0].f_A20[0]));
    fprintf(f, "NO P2/S25/A24[0]/S23/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[0].f_A20[1]));
    fprintf(f, "NO P2/S25/A24[0]/S23/A20[2]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[0].f_A20[2]));
    fprintf(f, "NO P2/S25/A24[0]/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[0].f_A22[0]));
    fprintf(f, "NO P2/S25/A24[0]/S23/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[0].f_A22[1]));
    fprintf(f, "NO P2/S25/A24[0]/S23/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[0].f_A22[2]));
    fprintf(f, "NO P2/S25/A24[1]/S23/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[1].f_A20[0]));
    fprintf(f, "NO P2/S25/A24[1]/S23/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[1].f_A20[1]));
    fprintf(f, "NO P2/S25/A24[1]/S23/A20[2]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[1].f_A20[2]));
    fprintf(f, "NO P2/S25/A24[1]/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[1].f_A22[0]));
    fprintf(f, "NO P2/S25/A24[1]/S23/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[1].f_A22[1]));
    fprintf(f, "NO P2/S25/A24[1]/S23/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[1].f_A22[2]));
    fprintf(f, "NO P2/S25/A24[2]/S23/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[2].f_A20[0]));
    fprintf(f, "NO P2/S25/A24[2]/S23/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[2].f_A20[1]));
    fprintf(f, "NO P2/S25/A24[2]/S23/A20[2]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[2].f_A20[2]));
    fprintf(f, "NO P2/S25/A24[2]/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[2].f_A22[0]));
    fprintf(f, "NO P2/S25/A24[2]/S23/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[2].f_A22[1]));
    fprintf(f, "NO P2/S25/A24[2]/S23/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[2].f_A22[2]));
    fprintf(f, "NO P2/S25/A24[3]/S23/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[3].f_A20[0]));
    fprintf(f, "NO P2/S25/A24[3]/S23/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[3].f_A20[1]));
    fprintf(f, "NO P2/S25/A24[3]/S23/A20[2]/L19 %zu\n", (size_t)offsetof(af_t_S25, f_A24[3].f_A20[2]));
    fprintf(f, "NO P2/S25/A24[3]/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[3].f_A22[0]));
    fprintf(f, "NO P2/S25/A24[3]/S23/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[3].f_A22[1]));
    fprintf(f, "NO P2/S25/A24[3]/S23/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S25, f_A24[3].f_A22[2]));
    fprintf(f, "NO P4/S36/L27 %zu\n", (size_t)offsetof(af_t_S36, f_L27));
    fprintf(f, "NO P4/S36/S33/L28 %zu\n", (size_t)offsetof(af_t_S36, f_S33.f_L28));
    fprintf(f, "NO P4/S36/S33/L29 %zu\n", (size_t)offsetof(af_t_S36, f_S33.f_L29));
    fprintf(f, "NO P4/S36/S33/L30 %zu\n", (size_t)offsetof(af_t_S36, f_S33.f_L30));
    fprintf(f, "NO P4/S36/S33/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S36, f_S33.f_A32[0]));
    fprintf(f, "NO P4/S36/S33/A32[1]/L31 %zu\n", (size_t)offsetof(af_t_S36, f_S33.f_A32[1]));
    fprintf(f, "NO P4/S36/S33/A32[2]/L31 %zu\n", (size_t)offsetof(af_t_S36, f_S33.f_A32[2]));
    fprintf(f, "NO P4/S36/L34 %zu\n", (size_t)offsetof(af_t_S36, f_L34));
    fprintf(f, "NO P4/S36/L35 %zu\n", (size_t)offsetof(af_t_S36, f_L35));
    fprintf(f, "NO P5/S39/L37 %zu\n", (size_t)offsetof(af_t_S39, f_L37));
    fprintf(f, "NO P5/S39/L38 %zu\n", (size_t)offsetof(af_t_S39, f_L38));
    fprintf(f, "NO P6/S53/A41[0]/L40 %zu\n", (size_t)offsetof(af_t_S53, f_A41[0]));
    fprintf(f, "NO P6/S53/A41[1]/L40 %zu\n", (size_t)offsetof(af_t_S53, f_A41[1]));
    fprintf(f, "NO P6/S53/L42 %zu\n", (size_t)offsetof(af_t_S53, f_L42));
    fprintf(f, "NO P6/S53/A51[0]/S50/L43 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_L43));
    fprintf(f, "NO P6/S53/A51[0]/S50/L44 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_L44));
    fprintf(f, "NO P6/S53/A51[0]/S50/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_A46[0]));
    fprintf(f, "NO P6/S53/A51[0]/S50/L47 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_L47));
    fprintf(f, "NO P6/S53/A51[0]/S50/A49[0]/L48 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_A49[0]));
    fprintf(f, "NO P6/S53/L52 %zu\n", (size_t)offsetof(af_t_S53, f_L52));
    fprintf(f, "NO P7/S56/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S56, f_A55[0]));
    fprintf(f, "NO P7/S56/A55[1]/L54 %zu\n", (size_t)offsetof(af_t_S56, f_A55[1]));
    fprintf(f, "NO P7/S56/A55[2]/L54 %zu\n", (size_t)offsetof(af_t_S56, f_A55[2]));
    fprintf(f, "NO P7/S56/A55[3]/L54 %zu\n", (size_t)offsetof(af_t_S56, f_A55[3]));
    fprintf(f, "NO P8/S58/L57 %zu\n", (size_t)offsetof(af_t_S58, f_L57));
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
    af_r = (float)((p_P2.f_A24[3].f_A22[1]) + (p_P2.f_A24[3].f_A20[0]));
    return af_r;
}
