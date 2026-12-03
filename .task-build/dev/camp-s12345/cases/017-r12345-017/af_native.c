/* AUTO-GENERATED native unit for case r12345-017. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S9 %zu %u\n", (size_t)sizeof(af_t_S9), (unsigned)_Alignof(af_t_S9));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S40 %zu %u\n", (size_t)sizeof(af_t_S40), (unsigned)_Alignof(af_t_S40));
    fprintf(f, "NL S58 %zu %u\n", (size_t)sizeof(af_t_S58), (unsigned)_Alignof(af_t_S58));
    fprintf(f, "NL S56 %zu %u\n", (size_t)sizeof(af_t_S56), (unsigned)_Alignof(af_t_S56));
    fprintf(f, "NL S46 %zu %u\n", (size_t)sizeof(af_t_S46), (unsigned)_Alignof(af_t_S46));
    fprintf(f, "NL S54 %zu %u\n", (size_t)sizeof(af_t_S54), (unsigned)_Alignof(af_t_S54));
    fprintf(f, "NO P0/S13/L0 %zu\n", (size_t)offsetof(af_t_S13, f_L0));
    fprintf(f, "NO P0/S13/L1 %zu\n", (size_t)offsetof(af_t_S13, f_L1));
    fprintf(f, "NO P0/S13/A10[0]/S9/L2 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0].f_L2));
    fprintf(f, "NO P0/S13/A10[0]/S9/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0].f_A4[0]));
    fprintf(f, "NO P0/S13/A10[0]/S9/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0].f_A4[1]));
    fprintf(f, "NO P0/S13/A10[0]/S9/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0].f_A6[0]));
    fprintf(f, "NO P0/S13/A10[0]/S9/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0].f_A6[1]));
    fprintf(f, "NO P0/S13/A10[0]/S9/L7 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0].f_L7));
    fprintf(f, "NO P0/S13/A10[0]/S9/L8 %zu\n", (size_t)offsetof(af_t_S13, f_A10[0].f_L8));
    fprintf(f, "NO P0/S13/L11 %zu\n", (size_t)offsetof(af_t_S13, f_L11));
    fprintf(f, "NO P0/S13/L12 %zu\n", (size_t)offsetof(af_t_S13, f_L12));
    fprintf(f, "NO P2/S19/S18/L15 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_L15));
    fprintf(f, "NO P2/S19/S18/L16 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_L16));
    fprintf(f, "NO P2/S19/S18/L17 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_L17));
    fprintf(f, "NO P3/S42/S23/L20 %zu\n", (size_t)offsetof(af_t_S42, f_S23.f_L20));
    fprintf(f, "NO P3/S42/S23/L21 %zu\n", (size_t)offsetof(af_t_S42, f_S23.f_L21));
    fprintf(f, "NO P3/S42/S23/L22 %zu\n", (size_t)offsetof(af_t_S42, f_S23.f_L22));
    fprintf(f, "NO P3/S42/S35/A25[0]/L24 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_A25[0]));
    fprintf(f, "NO P3/S42/S35/A25[1]/L24 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_A25[1]));
    fprintf(f, "NO P3/S42/S35/A25[2]/L24 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_A25[2]));
    fprintf(f, "NO P3/S42/S35/A25[3]/L24 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_A25[3]));
    fprintf(f, "NO P3/S42/S35/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_A27[0]));
    fprintf(f, "NO P3/S42/S35/A27[1]/L26 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_A27[1]));
    fprintf(f, "NO P3/S42/S35/A27[2]/L26 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_A27[2]));
    fprintf(f, "NO P3/S42/S35/S31/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_S31.f_A29[0]));
    fprintf(f, "NO P3/S42/S35/S31/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_S31.f_A29[1]));
    fprintf(f, "NO P3/S42/S35/S31/L30 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_S31.f_L30));
    fprintf(f, "NO P3/S42/S35/S33/L32 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_S33.f_L32));
    fprintf(f, "NO P3/S42/S35/L34 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_L34));
    fprintf(f, "NO P3/S42/A41[0]/S40/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_A41[0].f_A37[0]));
    fprintf(f, "NO P3/S42/A41[0]/S40/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A41[0].f_A39[0]));
    fprintf(f, "NO P3/S42/A41[0]/S40/A39[1]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A41[0].f_A39[1]));
    fprintf(f, "NO P3/S42/A41[1]/S40/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_A41[1].f_A37[0]));
    fprintf(f, "NO P3/S42/A41[1]/S40/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A41[1].f_A39[0]));
    fprintf(f, "NO P3/S42/A41[1]/S40/A39[1]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A41[1].f_A39[1]));
    fprintf(f, "NO P3/S42/A41[2]/S40/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_A41[2].f_A37[0]));
    fprintf(f, "NO P3/S42/A41[2]/S40/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A41[2].f_A39[0]));
    fprintf(f, "NO P3/S42/A41[2]/S40/A39[1]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A41[2].f_A39[1]));
    fprintf(f, "NO P4/S58/L43 %zu\n", (size_t)offsetof(af_t_S58, f_L43));
    fprintf(f, "NO P4/S58/L44 %zu\n", (size_t)offsetof(af_t_S58, f_L44));
    fprintf(f, "NO P4/S58/S56/S46/L45 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_S46.f_L45));
    fprintf(f, "NO P4/S58/S56/L47 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_L47));
    fprintf(f, "NO P4/S58/S56/A49[0]/L48 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_A49[0]));
    fprintf(f, "NO P4/S58/S56/A49[1]/L48 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_A49[1]));
    fprintf(f, "NO P4/S58/S56/A49[2]/L48 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_A49[2]));
    fprintf(f, "NO P4/S58/S56/A49[3]/L48 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_A49[3]));
    fprintf(f, "NO P4/S58/S56/S54/L50 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_S54.f_L50));
    fprintf(f, "NO P4/S58/S56/S54/A52[0]/L51 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_S54.f_A52[0]));
    fprintf(f, "NO P4/S58/S56/S54/A52[1]/L51 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_S54.f_A52[1]));
    fprintf(f, "NO P4/S58/S56/S54/L53 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_S54.f_L53));
    fprintf(f, "NO P4/S58/S56/L55 %zu\n", (size_t)offsetof(af_t_S58, f_S56.f_L55));
    fprintf(f, "NO P4/S58/L57 %zu\n", (size_t)offsetof(af_t_S58, f_L57));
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
    af_r = (uint64_t)((p_P3.f_S23.f_L20) + (p_P2.f_S18.f_L16));
    return af_r;
}
