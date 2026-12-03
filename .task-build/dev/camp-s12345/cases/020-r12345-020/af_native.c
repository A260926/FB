/* AUTO-GENERATED native unit for case r12345-020. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S2 %zu %u\n", (size_t)sizeof(af_t_S2), (unsigned)_Alignof(af_t_S2));
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S32 %zu %u\n", (size_t)sizeof(af_t_S32), (unsigned)_Alignof(af_t_S32));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S46 %zu %u\n", (size_t)sizeof(af_t_S46), (unsigned)_Alignof(af_t_S46));
    fprintf(f, "NO P0/S10/S2/L0 %zu\n", (size_t)offsetof(af_t_S10, f_S2.f_L0));
    fprintf(f, "NO P0/S10/S2/L1 %zu\n", (size_t)offsetof(af_t_S10, f_S2.f_L1));
    fprintf(f, "NO P0/S10/A5[0]/S4/L3 %zu\n", (size_t)offsetof(af_t_S10, f_A5[0].f_L3));
    fprintf(f, "NO P0/S10/L6 %zu\n", (size_t)offsetof(af_t_S10, f_L6));
    fprintf(f, "NO P0/S10/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S10, f_A8[0]));
    fprintf(f, "NO P0/S10/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S10, f_A8[1]));
    fprintf(f, "NO P0/S10/A8[2]/L7 %zu\n", (size_t)offsetof(af_t_S10, f_A8[2]));
    fprintf(f, "NO P0/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P1/S15/L11 %zu\n", (size_t)offsetof(af_t_S15, f_L11));
    fprintf(f, "NO P1/S15/L12 %zu\n", (size_t)offsetof(af_t_S15, f_L12));
    fprintf(f, "NO P1/S15/L13 %zu\n", (size_t)offsetof(af_t_S15, f_L13));
    fprintf(f, "NO P1/S15/L14 %zu\n", (size_t)offsetof(af_t_S15, f_L14));
    fprintf(f, "NO P3/S18/L17 %zu\n", (size_t)offsetof(af_t_S18, f_L17));
    fprintf(f, "NO P4/S32/A26[0]/S25/L19 %zu\n", (size_t)offsetof(af_t_S32, f_A26[0].f_L19));
    fprintf(f, "NO P4/S32/A26[0]/S25/L20 %zu\n", (size_t)offsetof(af_t_S32, f_A26[0].f_L20));
    fprintf(f, "NO P4/S32/A26[0]/S25/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S32, f_A26[0].f_A22[0]));
    fprintf(f, "NO P4/S32/A26[0]/S25/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S32, f_A26[0].f_A22[1]));
    fprintf(f, "NO P4/S32/A26[0]/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S32, f_A26[0].f_A24[0]));
    fprintf(f, "NO P4/S32/A26[0]/S25/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S32, f_A26[0].f_A24[1]));
    fprintf(f, "NO P4/S32/A26[0]/S25/A24[2]/L23 %zu\n", (size_t)offsetof(af_t_S32, f_A26[0].f_A24[2]));
    fprintf(f, "NO P4/S32/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S32, f_A28[0]));
    fprintf(f, "NO P4/S32/L29 %zu\n", (size_t)offsetof(af_t_S32, f_L29));
    fprintf(f, "NO P4/S32/L30 %zu\n", (size_t)offsetof(af_t_S32, f_L30));
    fprintf(f, "NO P4/S32/L31 %zu\n", (size_t)offsetof(af_t_S32, f_L31));
    fprintf(f, "NO RET/S46/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S46, f_A37[0]));
    fprintf(f, "NO RET/S46/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S46, f_A37[1]));
    fprintf(f, "NO RET/S46/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S46, f_A37[2]));
    fprintf(f, "NO RET/S46/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S46, f_A39[0]));
    fprintf(f, "NO RET/S46/A39[1]/L38 %zu\n", (size_t)offsetof(af_t_S46, f_A39[1]));
    fprintf(f, "NO RET/S46/A39[2]/L38 %zu\n", (size_t)offsetof(af_t_S46, f_A39[2]));
    fprintf(f, "NO RET/S46/L40 %zu\n", (size_t)offsetof(af_t_S46, f_L40));
    fprintf(f, "NO RET/S46/L41 %zu\n", (size_t)offsetof(af_t_S46, f_L41));
    fprintf(f, "NO RET/S46/A43[0]/L42 %zu\n", (size_t)offsetof(af_t_S46, f_A43[0]));
    fprintf(f, "NO RET/S46/A43[1]/L42 %zu\n", (size_t)offsetof(af_t_S46, f_A43[1]));
    fprintf(f, "NO RET/S46/A43[2]/L42 %zu\n", (size_t)offsetof(af_t_S46, f_A43[2]));
    fprintf(f, "NO RET/S46/A45[0]/L44 %zu\n", (size_t)offsetof(af_t_S46, f_A45[0]));
    fprintf(f, "NO RET/S46/A45[1]/L44 %zu\n", (size_t)offsetof(af_t_S46, f_A45[1]));
    fprintf(f, "NO RET/S46/A45[2]/L44 %zu\n", (size_t)offsetof(af_t_S46, f_A45[2]));
    fprintf(f, "NO RET/S46/A45[3]/L44 %zu\n", (size_t)offsetof(af_t_S46, f_A45[3]));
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
    af_r.f_A37[0] = (uint64_t)((p_P4.f_L30) + (2));
    af_r.f_A37[1] = (uint64_t)(p_P3.f_L17);
    af_r.f_A37[2] = (uint64_t)(p_P4.f_A26[0].f_A24[2]);
    af_r.f_A39[0] = (double)((p_P4.f_A26[0].f_L20) + (2));
    af_r.f_A39[1] = (double)((p_P4.f_L29) + (p_P4.f_A26[0].f_A22[0]));
    af_r.f_A39[2] = (double)(p_P1.f_L14);
    af_r.f_L40 = (uint64_t)((p_P4.f_A26[0].f_L20) + (3));
    af_r.f_L41 = (double)((p_P0.f_L9) + (1));
    af_r.f_A43[0] = (float)((p_P0.f_L6) + (p_P0.f_A5[0].f_L3));
    af_r.f_A43[1] = (float)((p_P0.f_S2.f_L0) + (p_P4.f_L30));
    af_r.f_A43[2] = (float)((p_P1.f_L13) + (3));
    af_r.f_A45[0] = (int32_t)((p_P1.f_L11) + (p_P4.f_A26[0].f_A24[2]));
    af_r.f_A45[1] = (int32_t)(p_P0.f_S2.f_L0);
    af_r.f_A45[2] = (int32_t)((p_P4.f_A26[0].f_L20) + (p_P4.f_A26[0].f_A24[2]));
    af_r.f_A45[3] = (int32_t)(p_P4.f_A26[0].f_L19);
    return af_r;
}
