/* AUTO-GENERATED native unit for case r2026-014. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S40 %zu %u\n", (size_t)sizeof(af_t_S40), (unsigned)_Alignof(af_t_S40));
    fprintf(f, "NO P4/S6/A5[0]/L4 %zu\n", (size_t)offsetof(af_t_S6, f_A5[0]));
    fprintf(f, "NO P7/S15/L9 %zu\n", (size_t)offsetof(af_t_S15, f_L9));
    fprintf(f, "NO P7/S15/L10 %zu\n", (size_t)offsetof(af_t_S15, f_L10));
    fprintf(f, "NO P7/S15/L11 %zu\n", (size_t)offsetof(af_t_S15, f_L11));
    fprintf(f, "NO P7/S15/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S15, f_A13[0]));
    fprintf(f, "NO P7/S15/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S15, f_A13[1]));
    fprintf(f, "NO P7/S15/A13[2]/L12 %zu\n", (size_t)offsetof(af_t_S15, f_A13[2]));
    fprintf(f, "NO P7/S15/A13[3]/L12 %zu\n", (size_t)offsetof(af_t_S15, f_A13[3]));
    fprintf(f, "NO P7/S15/L14 %zu\n", (size_t)offsetof(af_t_S15, f_L14));
    fprintf(f, "NO P9/S28/S20/L17 %zu\n", (size_t)offsetof(af_t_S28, f_S20.f_L17));
    fprintf(f, "NO P9/S28/S20/L18 %zu\n", (size_t)offsetof(af_t_S28, f_S20.f_L18));
    fprintf(f, "NO P9/S28/S20/L19 %zu\n", (size_t)offsetof(af_t_S28, f_S20.f_L19));
    fprintf(f, "NO P9/S28/A24[0]/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[0].f_A22[0]));
    fprintf(f, "NO P9/S28/A24[0]/S23/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[0].f_A22[1]));
    fprintf(f, "NO P9/S28/A24[0]/S23/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[0].f_A22[2]));
    fprintf(f, "NO P9/S28/A24[0]/S23/A22[3]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[0].f_A22[3]));
    fprintf(f, "NO P9/S28/A24[1]/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[1].f_A22[0]));
    fprintf(f, "NO P9/S28/A24[1]/S23/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[1].f_A22[1]));
    fprintf(f, "NO P9/S28/A24[1]/S23/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[1].f_A22[2]));
    fprintf(f, "NO P9/S28/A24[1]/S23/A22[3]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[1].f_A22[3]));
    fprintf(f, "NO P9/S28/A24[2]/S23/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[2].f_A22[0]));
    fprintf(f, "NO P9/S28/A24[2]/S23/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[2].f_A22[1]));
    fprintf(f, "NO P9/S28/A24[2]/S23/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[2].f_A22[2]));
    fprintf(f, "NO P9/S28/A24[2]/S23/A22[3]/L21 %zu\n", (size_t)offsetof(af_t_S28, f_A24[2].f_A22[3]));
    fprintf(f, "NO P9/S28/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S28, f_A26[0]));
    fprintf(f, "NO P9/S28/A26[1]/L25 %zu\n", (size_t)offsetof(af_t_S28, f_A26[1]));
    fprintf(f, "NO P9/S28/A26[2]/L25 %zu\n", (size_t)offsetof(af_t_S28, f_A26[2]));
    fprintf(f, "NO P9/S28/A26[3]/L25 %zu\n", (size_t)offsetof(af_t_S28, f_A26[3]));
    fprintf(f, "NO P9/S28/L27 %zu\n", (size_t)offsetof(af_t_S28, f_L27));
    fprintf(f, "NO RET/S40/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A31[0]));
    fprintf(f, "NO RET/S40/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A31[1]));
    fprintf(f, "NO RET/S40/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A31[2]));
    fprintf(f, "NO RET/S40/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S40, f_A33[0]));
    fprintf(f, "NO RET/S40/A33[1]/L32 %zu\n", (size_t)offsetof(af_t_S40, f_A33[1]));
    fprintf(f, "NO RET/S40/L34 %zu\n", (size_t)offsetof(af_t_S40, f_L34));
    fprintf(f, "NO RET/S40/L35 %zu\n", (size_t)offsetof(af_t_S40, f_L35));
    fprintf(f, "NO RET/S40/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A37[0]));
    fprintf(f, "NO RET/S40/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A37[1]));
    fprintf(f, "NO RET/S40/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A37[2]));
    fprintf(f, "NO RET/S40/A37[3]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A37[3]));
    fprintf(f, "NO RET/S40/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0]));
    fprintf(f, "NO RET/S40/A39[1]/L38 %zu\n", (size_t)offsetof(af_t_S40, f_A39[1]));
    fprintf(f, "NO RET/S40/A39[2]/L38 %zu\n", (size_t)offsetof(af_t_S40, f_A39[2]));
    fprintf(f, "NO RET/S40/A39[3]/L38 %zu\n", (size_t)offsetof(af_t_S40, f_A39[3]));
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
    af_r.f_A31[0] = (uint64_t)((p_P9.f_S20.f_L17) + (p_P9.f_A24[0].f_A22[3]));
    af_r.f_A31[1] = (uint64_t)((p_P1) + (2));
    af_r.f_A31[2] = (uint64_t)(p_P9.f_A24[0].f_A22[0]);
    af_r.f_A33[0] = (double)((p_P9.f_A24[1].f_A22[0]) + (3));
    af_r.f_A33[1] = (double)(p_P4.f_A5[0]);
    af_r.f_L34 = (uint64_t)((p_P9.f_A24[2].f_A22[3]) + (p_P9.f_A24[2].f_A22[0]));
    af_r.f_L35 = (double)((p_P7.f_A13[2]) + (p_P1));
    af_r.f_A37[0] = (float)(p_P2);
    af_r.f_A37[1] = (float)((p_P7.f_A13[2]) + (p_P7.f_L14));
    af_r.f_A37[2] = (float)((p_P9.f_A24[0].f_A22[0]) + (3));
    af_r.f_A37[3] = (float)((p_P7.f_A13[0]) + (p_P9.f_A26[0]));
    af_r.f_A39[0] = (int32_t)((p_P9.f_A24[2].f_A22[3]) + (p_P7.f_L14));
    af_r.f_A39[1] = (int32_t)((p_P9.f_A24[0].f_A22[0]) + (p_P8));
    af_r.f_A39[2] = (int32_t)((p_P1) + (3));
    af_r.f_A39[3] = (int32_t)((p_P7.f_L10) + (3));
    return af_r;
}
