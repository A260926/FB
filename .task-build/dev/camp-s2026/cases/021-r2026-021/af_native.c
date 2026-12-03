/* AUTO-GENERATED native unit for case r2026-021. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NO P4/S8/L4 %zu\n", (size_t)offsetof(af_t_S8, f_L4));
    fprintf(f, "NO P4/S8/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S8, f_A6[0]));
    fprintf(f, "NO P4/S8/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S8, f_A6[1]));
    fprintf(f, "NO P4/S8/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S8, f_A6[2]));
    fprintf(f, "NO P4/S8/A6[3]/L5 %zu\n", (size_t)offsetof(af_t_S8, f_A6[3]));
    fprintf(f, "NO P4/S8/L7 %zu\n", (size_t)offsetof(af_t_S8, f_L7));
    fprintf(f, "NO P5/S23/L9 %zu\n", (size_t)offsetof(af_t_S23, f_L9));
    fprintf(f, "NO P5/S23/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S23, f_A11[0]));
    fprintf(f, "NO P5/S23/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S23, f_A11[1]));
    fprintf(f, "NO P5/S23/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S23, f_A11[2]));
    fprintf(f, "NO P5/S23/S22/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_A13[0]));
    fprintf(f, "NO P5/S23/S22/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_A13[1]));
    fprintf(f, "NO P5/S23/S22/A13[2]/L12 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_A13[2]));
    fprintf(f, "NO P5/S23/S22/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_A15[0]));
    fprintf(f, "NO P5/S23/S22/S21/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S21.f_A17[0]));
    fprintf(f, "NO P5/S23/S22/S21/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S21.f_A17[1]));
    fprintf(f, "NO P5/S23/S22/S21/L18 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S21.f_L18));
    fprintf(f, "NO P5/S23/S22/S21/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S21.f_A20[0]));
    fprintf(f, "NO P6/S28/A25[0]/L24 %zu\n", (size_t)offsetof(af_t_S28, f_A25[0]));
    fprintf(f, "NO P6/S28/A25[1]/L24 %zu\n", (size_t)offsetof(af_t_S28, f_A25[1]));
    fprintf(f, "NO P6/S28/A25[2]/L24 %zu\n", (size_t)offsetof(af_t_S28, f_A25[2]));
    fprintf(f, "NO P6/S28/A25[3]/L24 %zu\n", (size_t)offsetof(af_t_S28, f_A25[3]));
    fprintf(f, "NO P6/S28/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S28, f_A27[0]));
    fprintf(f, "NO P8/S35/L30 %zu\n", (size_t)offsetof(af_t_S35, f_L30));
    fprintf(f, "NO P8/S35/L31 %zu\n", (size_t)offsetof(af_t_S35, f_L31));
    fprintf(f, "NO P8/S35/L32 %zu\n", (size_t)offsetof(af_t_S35, f_L32));
    fprintf(f, "NO P8/S35/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[0]));
    fprintf(f, "NO P8/S35/A34[1]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[1]));
    fprintf(f, "NO P8/S35/A34[2]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[2]));
    fprintf(f, "NO P8/S35/A34[3]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[3]));
    fprintf(f, "NO RET/S43/L36 %zu\n", (size_t)offsetof(af_t_S43, f_L36));
    fprintf(f, "NO RET/S43/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S43, f_A38[0]));
    fprintf(f, "NO RET/S43/A38[1]/L37 %zu\n", (size_t)offsetof(af_t_S43, f_A38[1]));
    fprintf(f, "NO RET/S43/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S43, f_A40[0]));
    fprintf(f, "NO RET/S43/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S43, f_A42[0]));
    fprintf(f, "NO RET/S43/A42[1]/L41 %zu\n", (size_t)offsetof(af_t_S43, f_A42[1]));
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
    af_r.f_L36 = (int32_t)(p_P6.f_A25[1]);
    af_r.f_A38[0] = (int8_t)((p_P5.f_S22.f_S21.f_A17[0]) + (p_P5.f_S22.f_A13[0]));
    af_r.f_A38[1] = (int8_t)((p_P6.f_A27[0]) + (p_P4.f_A6[0]));
    af_r.f_A40[0] = (float)((p_P3) + (p_P6.f_A25[2]));
    af_r.f_A42[0] = (int8_t)((p_P5.f_A11[1]) + (p_P1));
    af_r.f_A42[1] = (int8_t)((p_P5.f_S22.f_S21.f_A20[0]) + (2));
    return af_r;
}
