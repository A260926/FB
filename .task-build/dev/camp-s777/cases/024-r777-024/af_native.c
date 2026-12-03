/* AUTO-GENERATED native unit for case r777-024. */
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
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S32 %zu %u\n", (size_t)sizeof(af_t_S32), (unsigned)_Alignof(af_t_S32));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S44 %zu %u\n", (size_t)sizeof(af_t_S44), (unsigned)_Alignof(af_t_S44));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NL S55 %zu %u\n", (size_t)sizeof(af_t_S55), (unsigned)_Alignof(af_t_S55));
    fprintf(f, "NO P0/S3/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S3, f_A1[0]));
    fprintf(f, "NO P0/S3/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S3, f_A1[1]));
    fprintf(f, "NO P0/S3/A1[2]/L0 %zu\n", (size_t)offsetof(af_t_S3, f_A1[2]));
    fprintf(f, "NO P0/S3/A1[3]/L0 %zu\n", (size_t)offsetof(af_t_S3, f_A1[3]));
    fprintf(f, "NO P0/S3/L2 %zu\n", (size_t)offsetof(af_t_S3, f_L2));
    fprintf(f, "NO P4/S17/S15/L7 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_L7));
    fprintf(f, "NO P4/S17/S15/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_A9[0]));
    fprintf(f, "NO P4/S17/S15/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_A9[1]));
    fprintf(f, "NO P4/S17/S15/A9[2]/L8 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_A9[2]));
    fprintf(f, "NO P4/S17/S15/A9[3]/L8 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_A9[3]));
    fprintf(f, "NO P4/S17/S15/L10 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_L10));
    fprintf(f, "NO P4/S17/S15/L11 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_L11));
    fprintf(f, "NO P4/S17/S15/S14/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_S14.f_A13[0]));
    fprintf(f, "NO P4/S17/S15/S14/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_S14.f_A13[1]));
    fprintf(f, "NO P4/S17/S15/S14/A13[2]/L12 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_S14.f_A13[2]));
    fprintf(f, "NO P4/S17/S15/S14/A13[3]/L12 %zu\n", (size_t)offsetof(af_t_S17, f_S15.f_S14.f_A13[3]));
    fprintf(f, "NO P4/S17/L16 %zu\n", (size_t)offsetof(af_t_S17, f_L16));
    fprintf(f, "NO P6/S32/L19 %zu\n", (size_t)offsetof(af_t_S32, f_L19));
    fprintf(f, "NO P6/S32/L20 %zu\n", (size_t)offsetof(af_t_S32, f_L20));
    fprintf(f, "NO P6/S32/S26/L21 %zu\n", (size_t)offsetof(af_t_S32, f_S26.f_L21));
    fprintf(f, "NO P6/S32/S26/L22 %zu\n", (size_t)offsetof(af_t_S32, f_S26.f_L22));
    fprintf(f, "NO P6/S32/S26/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S32, f_S26.f_A24[0]));
    fprintf(f, "NO P6/S32/S26/L25 %zu\n", (size_t)offsetof(af_t_S32, f_S26.f_L25));
    fprintf(f, "NO P6/S32/S31/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S32, f_S31.f_A28[0]));
    fprintf(f, "NO P6/S32/S31/L29 %zu\n", (size_t)offsetof(af_t_S32, f_S31.f_L29));
    fprintf(f, "NO P6/S32/S31/L30 %zu\n", (size_t)offsetof(af_t_S32, f_S31.f_L30));
    fprintf(f, "NO P7/S44/L33 %zu\n", (size_t)offsetof(af_t_S44, f_L33));
    fprintf(f, "NO P7/S44/A39[0]/S38/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S44, f_A39[0].f_A35[0]));
    fprintf(f, "NO P7/S44/A39[0]/S38/A35[1]/L34 %zu\n", (size_t)offsetof(af_t_S44, f_A39[0].f_A35[1]));
    fprintf(f, "NO P7/S44/A39[0]/S38/A35[2]/L34 %zu\n", (size_t)offsetof(af_t_S44, f_A39[0].f_A35[2]));
    fprintf(f, "NO P7/S44/A39[0]/S38/A35[3]/L34 %zu\n", (size_t)offsetof(af_t_S44, f_A39[0].f_A35[3]));
    fprintf(f, "NO P7/S44/A39[0]/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_A39[0].f_A37[0]));
    fprintf(f, "NO P7/S44/A39[0]/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_A39[0].f_A37[1]));
    fprintf(f, "NO P7/S44/A39[0]/S38/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_A39[0].f_A37[2]));
    fprintf(f, "NO P7/S44/A39[0]/S38/A37[3]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_A39[0].f_A37[3]));
    fprintf(f, "NO P7/S44/L40 %zu\n", (size_t)offsetof(af_t_S44, f_L40));
    fprintf(f, "NO P7/S44/S43/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_A42[0]));
    fprintf(f, "NO P7/S44/S43/A42[1]/L41 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_A42[1]));
    fprintf(f, "NO P7/S44/S43/A42[2]/L41 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_A42[2]));
    fprintf(f, "NO RET/S55/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S55, f_A46[0]));
    fprintf(f, "NO RET/S55/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S55, f_A46[1]));
    fprintf(f, "NO RET/S55/A46[2]/L45 %zu\n", (size_t)offsetof(af_t_S55, f_A46[2]));
    fprintf(f, "NO RET/S55/A46[3]/L45 %zu\n", (size_t)offsetof(af_t_S55, f_A46[3]));
    fprintf(f, "NO RET/S55/A48[0]/L47 %zu\n", (size_t)offsetof(af_t_S55, f_A48[0]));
    fprintf(f, "NO RET/S55/A48[1]/L47 %zu\n", (size_t)offsetof(af_t_S55, f_A48[1]));
    fprintf(f, "NO RET/S55/A48[2]/L47 %zu\n", (size_t)offsetof(af_t_S55, f_A48[2]));
    fprintf(f, "NO RET/S55/L49 %zu\n", (size_t)offsetof(af_t_S55, f_L49));
    fprintf(f, "NO RET/S55/L50 %zu\n", (size_t)offsetof(af_t_S55, f_L50));
    fprintf(f, "NO RET/S55/A52[0]/L51 %zu\n", (size_t)offsetof(af_t_S55, f_A52[0]));
    fprintf(f, "NO RET/S55/A52[1]/L51 %zu\n", (size_t)offsetof(af_t_S55, f_A52[1]));
    fprintf(f, "NO RET/S55/A52[2]/L51 %zu\n", (size_t)offsetof(af_t_S55, f_A52[2]));
    fprintf(f, "NO RET/S55/A54[0]/L53 %zu\n", (size_t)offsetof(af_t_S55, f_A54[0]));
    fprintf(f, "NO RET/S55/A54[1]/L53 %zu\n", (size_t)offsetof(af_t_S55, f_A54[1]));
    fprintf(f, "NO RET/S55/A54[2]/L53 %zu\n", (size_t)offsetof(af_t_S55, f_A54[2]));
    fprintf(f, "NO RET/S55/A54[3]/L53 %zu\n", (size_t)offsetof(af_t_S55, f_A54[3]));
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
    af_r.f_A46[0] = (uint64_t)((p_P4.f_S15.f_A9[3]) + (2));
    af_r.f_A46[1] = (uint64_t)((p_P7.f_L33) + (2));
    af_r.f_A46[2] = (uint64_t)((p_P4.f_S15.f_A9[1]) + (1));
    af_r.f_A46[3] = (uint64_t)((p_P0.f_A1[0]) + (2));
    af_r.f_A48[0] = (double)(p_P1);
    af_r.f_A48[1] = (double)((p_P4.f_S15.f_S14.f_A13[2]) + (p_P4.f_S15.f_A9[3]));
    af_r.f_A48[2] = (double)((p_P4.f_S15.f_L11) + (3));
    af_r.f_L49 = (uint64_t)(p_P1);
    af_r.f_L50 = (double)((p_P4.f_S15.f_S14.f_A13[3]) + (p_P7.f_S43.f_A42[1]));
    af_r.f_A52[0] = (float)(p_P6.f_L19);
    af_r.f_A52[1] = (float)((p_P0.f_A1[3]) + (p_P4.f_S15.f_L7));
    af_r.f_A52[2] = (float)((p_P4.f_L16) + (p_P4.f_S15.f_L7));
    af_r.f_A54[0] = (int32_t)((p_P4.f_S15.f_A9[3]) + (3));
    af_r.f_A54[1] = (int32_t)((p_P6.f_S26.f_L22) + (1));
    af_r.f_A54[2] = (int32_t)((p_P4.f_S15.f_A9[2]) + (p_P4.f_S15.f_A9[1]));
    af_r.f_A54[3] = (int32_t)(p_P7.f_A39[0].f_A37[2]);
    return af_r;
}
