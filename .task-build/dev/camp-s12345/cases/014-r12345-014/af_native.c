/* AUTO-GENERATED native unit for case r12345-014. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S40 %zu %u\n", (size_t)sizeof(af_t_S40), (unsigned)_Alignof(af_t_S40));
    fprintf(f, "NO P1/S11/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S11, f_A2[0]));
    fprintf(f, "NO P1/S11/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S11, f_A2[1]));
    fprintf(f, "NO P1/S11/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S11, f_A2[2]));
    fprintf(f, "NO P1/S11/A2[3]/L1 %zu\n", (size_t)offsetof(af_t_S11, f_A2[3]));
    fprintf(f, "NO P1/S11/S10/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A4[0]));
    fprintf(f, "NO P1/S11/S10/L5 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L5));
    fprintf(f, "NO P1/S11/S10/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A7[0]));
    fprintf(f, "NO P1/S11/S10/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A7[1]));
    fprintf(f, "NO P1/S11/S10/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L8));
    fprintf(f, "NO P1/S11/S10/L9 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_L9));
    fprintf(f, "NO P2/S13/L12 %zu\n", (size_t)offsetof(af_t_S13, f_L12));
    fprintf(f, "NO P4/S18/L15 %zu\n", (size_t)offsetof(af_t_S18, f_L15));
    fprintf(f, "NO P4/S18/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0]));
    fprintf(f, "NO P4/S18/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[1]));
    fprintf(f, "NO P4/S18/A17[2]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[2]));
    fprintf(f, "NO P4/S18/A17[3]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[3]));
    fprintf(f, "NO P5/S24/L19 %zu\n", (size_t)offsetof(af_t_S24, f_L19));
    fprintf(f, "NO P5/S24/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S24, f_A21[0]));
    fprintf(f, "NO P5/S24/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S24, f_A21[1]));
    fprintf(f, "NO P5/S24/A21[2]/L20 %zu\n", (size_t)offsetof(af_t_S24, f_A21[2]));
    fprintf(f, "NO P5/S24/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0]));
    fprintf(f, "NO P5/S24/A23[1]/L22 %zu\n", (size_t)offsetof(af_t_S24, f_A23[1]));
    fprintf(f, "NO P5/S24/A23[2]/L22 %zu\n", (size_t)offsetof(af_t_S24, f_A23[2]));
    fprintf(f, "NO P5/S24/A23[3]/L22 %zu\n", (size_t)offsetof(af_t_S24, f_A23[3]));
    fprintf(f, "NO P6/S28/L25 %zu\n", (size_t)offsetof(af_t_S28, f_L25));
    fprintf(f, "NO P6/S28/L26 %zu\n", (size_t)offsetof(af_t_S28, f_L26));
    fprintf(f, "NO P6/S28/L27 %zu\n", (size_t)offsetof(af_t_S28, f_L27));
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
    af_r.f_A31[0] = (uint64_t)((p_P1.f_S10.f_A7[0]) + (3));
    af_r.f_A31[1] = (uint64_t)((p_P4.f_A17[2]) + (1));
    af_r.f_A31[2] = (uint64_t)(p_P1.f_A2[1]);
    af_r.f_A33[0] = (double)(p_P5.f_A23[2]);
    af_r.f_A33[1] = (double)((p_P1.f_S10.f_L9) + (3));
    af_r.f_L34 = (uint64_t)((p_P1.f_S10.f_A4[0]) + (p_P5.f_A23[0]));
    af_r.f_L35 = (double)((p_P4.f_A17[2]) + (p_P6.f_L26));
    af_r.f_A37[0] = (float)(p_P0);
    af_r.f_A37[1] = (float)((p_P4.f_A17[1]) + (3));
    af_r.f_A37[2] = (float)((p_P5.f_A23[3]) + (p_P1.f_S10.f_A7[0]));
    af_r.f_A37[3] = (float)(p_P5.f_A21[2]);
    af_r.f_A39[0] = (int32_t)((p_P5.f_A21[2]) + (p_P5.f_A21[1]));
    af_r.f_A39[1] = (int32_t)(p_P5.f_A21[0]);
    af_r.f_A39[2] = (int32_t)((p_P1.f_A2[0]) + (p_P5.f_A23[3]));
    af_r.f_A39[3] = (int32_t)((p_P5.f_A23[0]) + (1));
    return af_r;
}
