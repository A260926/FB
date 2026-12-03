/* AUTO-GENERATED native unit for case r999001-024. */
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
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S29 %zu %u\n", (size_t)sizeof(af_t_S29), (unsigned)_Alignof(af_t_S29));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S54 %zu %u\n", (size_t)sizeof(af_t_S54), (unsigned)_Alignof(af_t_S54));
    fprintf(f, "NL S52 %zu %u\n", (size_t)sizeof(af_t_S52), (unsigned)_Alignof(af_t_S52));
    fprintf(f, "NL S51 %zu %u\n", (size_t)sizeof(af_t_S51), (unsigned)_Alignof(af_t_S51));
    fprintf(f, "NO P0/S2/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S2, f_A1[0]));
    fprintf(f, "NO P0/S2/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S2, f_A1[1]));
    fprintf(f, "NO P1/S22/L3 %zu\n", (size_t)offsetof(af_t_S22, f_L3));
    fprintf(f, "NO P1/S22/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S22, f_A5[0]));
    fprintf(f, "NO P1/S22/S11/L6 %zu\n", (size_t)offsetof(af_t_S22, f_S11.f_L6));
    fprintf(f, "NO P1/S22/S11/L7 %zu\n", (size_t)offsetof(af_t_S22, f_S11.f_L7));
    fprintf(f, "NO P1/S22/S11/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S22, f_S11.f_A9[0]));
    fprintf(f, "NO P1/S22/S11/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S22, f_S11.f_A9[1]));
    fprintf(f, "NO P1/S22/S11/A9[2]/L8 %zu\n", (size_t)offsetof(af_t_S22, f_S11.f_A9[2]));
    fprintf(f, "NO P1/S22/S11/A9[3]/L8 %zu\n", (size_t)offsetof(af_t_S22, f_S11.f_A9[3]));
    fprintf(f, "NO P1/S22/S11/L10 %zu\n", (size_t)offsetof(af_t_S22, f_S11.f_L10));
    fprintf(f, "NO P1/S22/S20/S14/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S22, f_S20.f_S14.f_A13[0]));
    fprintf(f, "NO P1/S22/S20/S14/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S22, f_S20.f_S14.f_A13[1]));
    fprintf(f, "NO P1/S22/S20/S14/A13[2]/L12 %zu\n", (size_t)offsetof(af_t_S22, f_S20.f_S14.f_A13[2]));
    fprintf(f, "NO P1/S22/S20/L15 %zu\n", (size_t)offsetof(af_t_S22, f_S20.f_L15));
    fprintf(f, "NO P1/S22/S20/S17/L16 %zu\n", (size_t)offsetof(af_t_S22, f_S20.f_S17.f_L16));
    fprintf(f, "NO P1/S22/S20/L18 %zu\n", (size_t)offsetof(af_t_S22, f_S20.f_L18));
    fprintf(f, "NO P1/S22/S20/L19 %zu\n", (size_t)offsetof(af_t_S22, f_S20.f_L19));
    fprintf(f, "NO P1/S22/L21 %zu\n", (size_t)offsetof(af_t_S22, f_L21));
    fprintf(f, "NO P3/S29/L24 %zu\n", (size_t)offsetof(af_t_S29, f_L24));
    fprintf(f, "NO P3/S29/L25 %zu\n", (size_t)offsetof(af_t_S29, f_L25));
    fprintf(f, "NO P3/S29/L26 %zu\n", (size_t)offsetof(af_t_S29, f_L26));
    fprintf(f, "NO P3/S29/L27 %zu\n", (size_t)offsetof(af_t_S29, f_L27));
    fprintf(f, "NO P3/S29/L28 %zu\n", (size_t)offsetof(af_t_S29, f_L28));
    fprintf(f, "NO P4/S43/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S43, f_A31[0]));
    fprintf(f, "NO P4/S43/S42/L32 %zu\n", (size_t)offsetof(af_t_S43, f_S42.f_L32));
    fprintf(f, "NO P4/S43/S42/L33 %zu\n", (size_t)offsetof(af_t_S43, f_S42.f_L33));
    fprintf(f, "NO P4/S43/S42/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S43, f_S42.f_A35[0]));
    fprintf(f, "NO P4/S43/S42/S39/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S43, f_S42.f_S39.f_A37[0]));
    fprintf(f, "NO P4/S43/S42/S39/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S43, f_S42.f_S39.f_A37[1]));
    fprintf(f, "NO P4/S43/S42/S39/L38 %zu\n", (size_t)offsetof(af_t_S43, f_S42.f_S39.f_L38));
    fprintf(f, "NO P4/S43/S42/A41[0]/L40 %zu\n", (size_t)offsetof(af_t_S43, f_S42.f_A41[0]));
    fprintf(f, "NO P4/S43/S42/A41[1]/L40 %zu\n", (size_t)offsetof(af_t_S43, f_S42.f_A41[1]));
    fprintf(f, "NO P6/S54/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S54, f_A46[0]));
    fprintf(f, "NO P6/S54/A48[0]/L47 %zu\n", (size_t)offsetof(af_t_S54, f_A48[0]));
    fprintf(f, "NO P6/S54/A48[1]/L47 %zu\n", (size_t)offsetof(af_t_S54, f_A48[1]));
    fprintf(f, "NO P6/S54/S52/S51/A50[0]/L49 %zu\n", (size_t)offsetof(af_t_S54, f_S52.f_S51.f_A50[0]));
    fprintf(f, "NO P6/S54/L53 %zu\n", (size_t)offsetof(af_t_S54, f_L53));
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
    af_r = (uint16_t)((p_P1.f_S11.f_A9[2]) + (3));
    return af_r;
}
