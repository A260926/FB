/* AUTO-GENERATED native unit for case r777-012. */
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
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S29 %zu %u\n", (size_t)sizeof(af_t_S29), (unsigned)_Alignof(af_t_S29));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "NO P3/S24/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S24, f_A5[0]));
    fprintf(f, "NO P3/S24/A5[1]/L4 %zu\n", (size_t)offsetof(af_t_S24, f_A5[1]));
    fprintf(f, "NO P3/S24/A5[2]/L4 %zu\n", (size_t)offsetof(af_t_S24, f_A5[2]));
    fprintf(f, "NO P3/S24/A5[3]/L4 %zu\n", (size_t)offsetof(af_t_S24, f_A5[3]));
    fprintf(f, "NO P3/S24/L6 %zu\n", (size_t)offsetof(af_t_S24, f_L6));
    fprintf(f, "NO P3/S24/L7 %zu\n", (size_t)offsetof(af_t_S24, f_L7));
    fprintf(f, "NO P3/S24/S22/L8 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_L8));
    fprintf(f, "NO P3/S24/S22/S16/L9 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_L9));
    fprintf(f, "NO P3/S24/S22/S16/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_A11[0]));
    fprintf(f, "NO P3/S24/S22/S16/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_A11[1]));
    fprintf(f, "NO P3/S24/S22/S16/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_A11[2]));
    fprintf(f, "NO P3/S24/S22/S16/L12 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_L12));
    fprintf(f, "NO P3/S24/S22/S16/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_A14[0]));
    fprintf(f, "NO P3/S24/S22/S16/A14[1]/L13 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_A14[1]));
    fprintf(f, "NO P3/S24/S22/S16/A14[2]/L13 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_A14[2]));
    fprintf(f, "NO P3/S24/S22/S16/L15 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_S16.f_L15));
    fprintf(f, "NO P3/S24/S22/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_A18[0]));
    fprintf(f, "NO P3/S24/S22/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_A18[1]));
    fprintf(f, "NO P3/S24/S22/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_A20[0]));
    fprintf(f, "NO P3/S24/S22/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_A20[1]));
    fprintf(f, "NO P3/S24/S22/A20[2]/L19 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_A20[2]));
    fprintf(f, "NO P3/S24/S22/L21 %zu\n", (size_t)offsetof(af_t_S24, f_S22.f_L21));
    fprintf(f, "NO P3/S24/L23 %zu\n", (size_t)offsetof(af_t_S24, f_L23));
    fprintf(f, "NO P5/S29/L26 %zu\n", (size_t)offsetof(af_t_S29, f_L26));
    fprintf(f, "NO P5/S29/L27 %zu\n", (size_t)offsetof(af_t_S29, f_L27));
    fprintf(f, "NO P5/S29/L28 %zu\n", (size_t)offsetof(af_t_S29, f_L28));
    fprintf(f, "NO P6/S34/L30 %zu\n", (size_t)offsetof(af_t_S34, f_L30));
    fprintf(f, "NO P6/S34/L31 %zu\n", (size_t)offsetof(af_t_S34, f_L31));
    fprintf(f, "NO P6/S34/L32 %zu\n", (size_t)offsetof(af_t_S34, f_L32));
    fprintf(f, "NO P6/S34/L33 %zu\n", (size_t)offsetof(af_t_S34, f_L33));
    fprintf(f, "NO RET/S38/L36 %zu\n", (size_t)offsetof(af_t_S38, f_L36));
    fprintf(f, "NO RET/S38/L37 %zu\n", (size_t)offsetof(af_t_S38, f_L37));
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
    af_r.f_L36 = (float)((p_P3.f_S22.f_A20[2]) + (3));
    af_r.f_L37 = (int32_t)((p_P5.f_L27) + (2));
    return af_r;
}
