/* AUTO-GENERATED native unit for case r777-023. */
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
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S37 %zu %u\n", (size_t)sizeof(af_t_S37), (unsigned)_Alignof(af_t_S37));
    fprintf(f, "NL S48 %zu %u\n", (size_t)sizeof(af_t_S48), (unsigned)_Alignof(af_t_S48));
    fprintf(f, "NO P0/S3/L0 %zu\n", (size_t)offsetof(af_t_S3, f_L0));
    fprintf(f, "NO P0/S3/L1 %zu\n", (size_t)offsetof(af_t_S3, f_L1));
    fprintf(f, "NO P0/S3/L2 %zu\n", (size_t)offsetof(af_t_S3, f_L2));
    fprintf(f, "NO P4/S13/S10/L7 %zu\n", (size_t)offsetof(af_t_S13, f_S10.f_L7));
    fprintf(f, "NO P4/S13/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S13, f_S10.f_A9[0]));
    fprintf(f, "NO P4/S13/S10/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S13, f_S10.f_A9[1]));
    fprintf(f, "NO P4/S13/S10/A9[2]/L8 %zu\n", (size_t)offsetof(af_t_S13, f_S10.f_A9[2]));
    fprintf(f, "NO P4/S13/S10/A9[3]/L8 %zu\n", (size_t)offsetof(af_t_S13, f_S10.f_A9[3]));
    fprintf(f, "NO P4/S13/L11 %zu\n", (size_t)offsetof(af_t_S13, f_L11));
    fprintf(f, "NO P4/S13/L12 %zu\n", (size_t)offsetof(af_t_S13, f_L12));
    fprintf(f, "NO P6/S16/L15 %zu\n", (size_t)offsetof(af_t_S16, f_L15));
    fprintf(f, "NO P7/S28/S22/L17 %zu\n", (size_t)offsetof(af_t_S28, f_S22.f_L17));
    fprintf(f, "NO P7/S28/S22/L18 %zu\n", (size_t)offsetof(af_t_S28, f_S22.f_L18));
    fprintf(f, "NO P7/S28/S22/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S28, f_S22.f_A20[0]));
    fprintf(f, "NO P7/S28/S22/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S28, f_S22.f_A20[1]));
    fprintf(f, "NO P7/S28/S22/A20[2]/L19 %zu\n", (size_t)offsetof(af_t_S28, f_S22.f_A20[2]));
    fprintf(f, "NO P7/S28/S22/L21 %zu\n", (size_t)offsetof(af_t_S28, f_S22.f_L21));
    fprintf(f, "NO P7/S28/L23 %zu\n", (size_t)offsetof(af_t_S28, f_L23));
    fprintf(f, "NO P7/S28/L24 %zu\n", (size_t)offsetof(af_t_S28, f_L24));
    fprintf(f, "NO P7/S28/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S28, f_A26[0]));
    fprintf(f, "NO P7/S28/A26[1]/L25 %zu\n", (size_t)offsetof(af_t_S28, f_A26[1]));
    fprintf(f, "NO P7/S28/L27 %zu\n", (size_t)offsetof(af_t_S28, f_L27));
    fprintf(f, "NO P9/S35/L30 %zu\n", (size_t)offsetof(af_t_S35, f_L30));
    fprintf(f, "NO P9/S35/L31 %zu\n", (size_t)offsetof(af_t_S35, f_L31));
    fprintf(f, "NO P9/S35/L32 %zu\n", (size_t)offsetof(af_t_S35, f_L32));
    fprintf(f, "NO P9/S35/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[0]));
    fprintf(f, "NO P9/S35/A34[1]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[1]));
    fprintf(f, "NO P9/S35/A34[2]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[2]));
    fprintf(f, "NO P9/S35/A34[3]/L33 %zu\n", (size_t)offsetof(af_t_S35, f_A34[3]));
    fprintf(f, "NO P10/S39/S37/L36 %zu\n", (size_t)offsetof(af_t_S39, f_S37.f_L36));
    fprintf(f, "NO P10/S39/L38 %zu\n", (size_t)offsetof(af_t_S39, f_L38));
    fprintf(f, "NO RET/S48/A41[0]/L40 %zu\n", (size_t)offsetof(af_t_S48, f_A41[0]));
    fprintf(f, "NO RET/S48/A41[1]/L40 %zu\n", (size_t)offsetof(af_t_S48, f_A41[1]));
    fprintf(f, "NO RET/S48/A43[0]/L42 %zu\n", (size_t)offsetof(af_t_S48, f_A43[0]));
    fprintf(f, "NO RET/S48/A43[1]/L42 %zu\n", (size_t)offsetof(af_t_S48, f_A43[1]));
    fprintf(f, "NO RET/S48/A43[2]/L42 %zu\n", (size_t)offsetof(af_t_S48, f_A43[2]));
    fprintf(f, "NO RET/S48/L44 %zu\n", (size_t)offsetof(af_t_S48, f_L44));
    fprintf(f, "NO RET/S48/L45 %zu\n", (size_t)offsetof(af_t_S48, f_L45));
    fprintf(f, "NO RET/S48/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S48, f_A47[0]));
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
af_arg_P9_t af_obs_P9;
af_arg_P10_t af_obs_P10;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_obs_P7 = p_P7;
    af_obs_P8 = p_P8;
    af_obs_P9 = p_P9;
    af_obs_P10 = p_P10;
    af_R_t af_r;
    af_r.f_A41[0] = (float)((p_P7.f_S22.f_A20[1]) + (p_P4.f_S10.f_A9[1]));
    af_r.f_A41[1] = (float)((p_P4.f_S10.f_A9[0]) + (3));
    af_r.f_A43[0] = (int8_t)((p_P7.f_S22.f_L18) + (3));
    af_r.f_A43[1] = (int8_t)(p_P7.f_S22.f_L17);
    af_r.f_A43[2] = (int8_t)(p_P4.f_L11);
    af_r.f_L44 = (uint16_t)((p_P9.f_A34[1]) + (2));
    af_r.f_L45 = (int8_t)(p_P7.f_A26[0]);
    af_r.f_A47[0] = (int32_t)((p_P4.f_S10.f_A9[2]) + (1));
    return af_r;
}
