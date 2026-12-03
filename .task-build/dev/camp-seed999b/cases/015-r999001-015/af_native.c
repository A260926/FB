/* AUTO-GENERATED native unit for case r999001-015. */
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
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S44 %zu %u\n", (size_t)sizeof(af_t_S44), (unsigned)_Alignof(af_t_S44));
    fprintf(f, "NO P0/S2/L0 %zu\n", (size_t)offsetof(af_t_S2, f_L0));
    fprintf(f, "NO P0/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO P2/S15/L4 %zu\n", (size_t)offsetof(af_t_S15, f_L4));
    fprintf(f, "NO P2/S15/S14/L5 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_L5));
    fprintf(f, "NO P2/S15/S14/S12/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_S12.f_A7[0]));
    fprintf(f, "NO P2/S15/S14/S12/L8 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_S12.f_L8));
    fprintf(f, "NO P2/S15/S14/S12/L9 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_S12.f_L9));
    fprintf(f, "NO P2/S15/S14/S12/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_S12.f_A11[0]));
    fprintf(f, "NO P2/S15/S14/S12/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_S12.f_A11[1]));
    fprintf(f, "NO P2/S15/S14/S12/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_S12.f_A11[2]));
    fprintf(f, "NO P2/S15/S14/S12/A11[3]/L10 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_S12.f_A11[3]));
    fprintf(f, "NO P2/S15/S14/L13 %zu\n", (size_t)offsetof(af_t_S15, f_S14.f_L13));
    fprintf(f, "NO P5/S26/A25[0]/S24/L18 %zu\n", (size_t)offsetof(af_t_S26, f_A25[0].f_L18));
    fprintf(f, "NO P5/S26/A25[0]/S24/L19 %zu\n", (size_t)offsetof(af_t_S26, f_A25[0].f_L19));
    fprintf(f, "NO P5/S26/A25[0]/S24/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S26, f_A25[0].f_A21[0]));
    fprintf(f, "NO P5/S26/A25[0]/S24/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S26, f_A25[0].f_A21[1]));
    fprintf(f, "NO P5/S26/A25[0]/S24/A21[2]/L20 %zu\n", (size_t)offsetof(af_t_S26, f_A25[0].f_A21[2]));
    fprintf(f, "NO P5/S26/A25[0]/S24/A21[3]/L20 %zu\n", (size_t)offsetof(af_t_S26, f_A25[0].f_A21[3]));
    fprintf(f, "NO P5/S26/A25[0]/S24/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S26, f_A25[0].f_A23[0]));
    fprintf(f, "NO P6/S30/L27 %zu\n", (size_t)offsetof(af_t_S30, f_L27));
    fprintf(f, "NO P6/S30/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[0]));
    fprintf(f, "NO P6/S30/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[1]));
    fprintf(f, "NO P6/S30/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[2]));
    fprintf(f, "NO P6/S30/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[3]));
    fprintf(f, "NO P7/S33/L31 %zu\n", (size_t)offsetof(af_t_S33, f_L31));
    fprintf(f, "NO P7/S33/L32 %zu\n", (size_t)offsetof(af_t_S33, f_L32));
    fprintf(f, "NO RET/S44/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S44, f_A35[0]));
    fprintf(f, "NO RET/S44/A35[1]/L34 %zu\n", (size_t)offsetof(af_t_S44, f_A35[1]));
    fprintf(f, "NO RET/S44/A35[2]/L34 %zu\n", (size_t)offsetof(af_t_S44, f_A35[2]));
    fprintf(f, "NO RET/S44/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_A37[0]));
    fprintf(f, "NO RET/S44/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_A37[1]));
    fprintf(f, "NO RET/S44/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_A37[2]));
    fprintf(f, "NO RET/S44/L38 %zu\n", (size_t)offsetof(af_t_S44, f_L38));
    fprintf(f, "NO RET/S44/L39 %zu\n", (size_t)offsetof(af_t_S44, f_L39));
    fprintf(f, "NO RET/S44/A41[0]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_A41[0]));
    fprintf(f, "NO RET/S44/A41[1]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_A41[1]));
    fprintf(f, "NO RET/S44/A41[2]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_A41[2]));
    fprintf(f, "NO RET/S44/A41[3]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_A41[3]));
    fprintf(f, "NO RET/S44/A43[0]/L42 %zu\n", (size_t)offsetof(af_t_S44, f_A43[0]));
    fprintf(f, "NO RET/S44/A43[1]/L42 %zu\n", (size_t)offsetof(af_t_S44, f_A43[1]));
    fprintf(f, "NO RET/S44/A43[2]/L42 %zu\n", (size_t)offsetof(af_t_S44, f_A43[2]));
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
    af_r.f_A35[0] = (uint64_t)((p_P2.f_S14.f_S12.f_A7[0]) + (3));
    af_r.f_A35[1] = (uint64_t)(p_P6.f_A29[3]);
    af_r.f_A35[2] = (uint64_t)((p_P6.f_A29[3]) + (1));
    af_r.f_A37[0] = (double)((p_P2.f_S14.f_S12.f_A7[0]) + (2));
    af_r.f_A37[1] = (double)((p_P6.f_L27) + (2));
    af_r.f_A37[2] = (double)((p_P7.f_L31) + (p_P5.f_A25[0].f_A21[1]));
    af_r.f_L38 = (uint64_t)((p_P6.f_A29[1]) + (p_P0.f_L1));
    af_r.f_L39 = (double)((p_P2.f_S14.f_S12.f_L9) + (3));
    af_r.f_A41[0] = (float)(p_P2.f_S14.f_S12.f_A11[1]);
    af_r.f_A41[1] = (float)(p_P2.f_S14.f_L5);
    af_r.f_A41[2] = (float)((p_P2.f_S14.f_S12.f_A11[1]) + (p_P6.f_A29[2]));
    af_r.f_A41[3] = (float)(p_P5.f_A25[0].f_L18);
    af_r.f_A43[0] = (int32_t)(p_P2.f_S14.f_S12.f_A11[2]);
    af_r.f_A43[1] = (int32_t)((p_P5.f_A25[0].f_L19) + (p_P2.f_S14.f_S12.f_A11[0]));
    af_r.f_A43[2] = (int32_t)((p_P5.f_A25[0].f_A21[3]) + (p_P2.f_S14.f_S12.f_L8));
    return af_r;
}
