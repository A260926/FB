/* AUTO-GENERATED native unit for case r3016-012. */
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
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S27 %zu %u\n", (size_t)sizeof(af_t_S27), (unsigned)_Alignof(af_t_S27));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S40 %zu %u\n", (size_t)sizeof(af_t_S40), (unsigned)_Alignof(af_t_S40));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S50 %zu %u\n", (size_t)sizeof(af_t_S50), (unsigned)_Alignof(af_t_S50));
    fprintf(f, "NL S46 %zu %u\n", (size_t)sizeof(af_t_S46), (unsigned)_Alignof(af_t_S46));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S62 %zu %u\n", (size_t)sizeof(af_t_S62), (unsigned)_Alignof(af_t_S62));
    fprintf(f, "NL S61 %zu %u\n", (size_t)sizeof(af_t_S61), (unsigned)_Alignof(af_t_S61));
    fprintf(f, "NL S60 %zu %u\n", (size_t)sizeof(af_t_S60), (unsigned)_Alignof(af_t_S60));
    fprintf(f, "NL S73 %zu %u\n", (size_t)sizeof(af_t_S73), (unsigned)_Alignof(af_t_S73));
    fprintf(f, "NO P0/S8/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S8, f_A1[0]));
    fprintf(f, "NO P0/S8/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S8, f_A1[1]));
    fprintf(f, "NO P0/S8/S5/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S8, f_S5.f_A3[0]));
    fprintf(f, "NO P0/S8/S5/A3[1]/L2 %zu\n", (size_t)offsetof(af_t_S8, f_S5.f_A3[1]));
    fprintf(f, "NO P0/S8/S5/L4 %zu\n", (size_t)offsetof(af_t_S8, f_S5.f_L4));
    fprintf(f, "NO P0/S8/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S8, f_A7[0]));
    fprintf(f, "NO P0/S8/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S8, f_A7[1]));
    fprintf(f, "NO P0/S8/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S8, f_A7[2]));
    fprintf(f, "NO P1/S12/L9 %zu\n", (size_t)offsetof(af_t_S12, f_L9));
    fprintf(f, "NO P1/S12/L10 %zu\n", (size_t)offsetof(af_t_S12, f_L10));
    fprintf(f, "NO P1/S12/L11 %zu\n", (size_t)offsetof(af_t_S12, f_L11));
    fprintf(f, "NO P2/S16/L13 %zu\n", (size_t)offsetof(af_t_S16, f_L13));
    fprintf(f, "NO P2/S16/L14 %zu\n", (size_t)offsetof(af_t_S16, f_L14));
    fprintf(f, "NO P2/S16/L15 %zu\n", (size_t)offsetof(af_t_S16, f_L15));
    fprintf(f, "NO P3/S27/L17 %zu\n", (size_t)offsetof(af_t_S27, f_L17));
    fprintf(f, "NO P3/S27/A22[0]/S21/L18 %zu\n", (size_t)offsetof(af_t_S27, f_A22[0].f_L18));
    fprintf(f, "NO P3/S27/A22[0]/S21/L19 %zu\n", (size_t)offsetof(af_t_S27, f_A22[0].f_L19));
    fprintf(f, "NO P3/S27/A22[0]/S21/L20 %zu\n", (size_t)offsetof(af_t_S27, f_A22[0].f_L20));
    fprintf(f, "NO P3/S27/A22[1]/S21/L18 %zu\n", (size_t)offsetof(af_t_S27, f_A22[1].f_L18));
    fprintf(f, "NO P3/S27/A22[1]/S21/L19 %zu\n", (size_t)offsetof(af_t_S27, f_A22[1].f_L19));
    fprintf(f, "NO P3/S27/A22[1]/S21/L20 %zu\n", (size_t)offsetof(af_t_S27, f_A22[1].f_L20));
    fprintf(f, "NO P3/S27/A22[2]/S21/L18 %zu\n", (size_t)offsetof(af_t_S27, f_A22[2].f_L18));
    fprintf(f, "NO P3/S27/A22[2]/S21/L19 %zu\n", (size_t)offsetof(af_t_S27, f_A22[2].f_L19));
    fprintf(f, "NO P3/S27/A22[2]/S21/L20 %zu\n", (size_t)offsetof(af_t_S27, f_A22[2].f_L20));
    fprintf(f, "NO P3/S27/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S27, f_A24[0]));
    fprintf(f, "NO P3/S27/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S27, f_A24[1]));
    fprintf(f, "NO P3/S27/A24[2]/L23 %zu\n", (size_t)offsetof(af_t_S27, f_A24[2]));
    fprintf(f, "NO P3/S27/L25 %zu\n", (size_t)offsetof(af_t_S27, f_L25));
    fprintf(f, "NO P3/S27/L26 %zu\n", (size_t)offsetof(af_t_S27, f_L26));
    fprintf(f, "NO P4/S40/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S40, f_A29[0]));
    fprintf(f, "NO P4/S40/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S40, f_A29[1]));
    fprintf(f, "NO P4/S40/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S40, f_A29[2]));
    fprintf(f, "NO P4/S40/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S40, f_A29[3]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A31[0]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A31[1]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A31[2]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A31[3]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A31[3]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A33[0]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A33[1]/L32 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A33[1]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A33[2]/L32 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A33[2]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A35[0]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A35[1]/L34 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A35[1]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A35[2]/L34 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A35[2]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A35[3]/L34 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A35[3]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A37[0]));
    fprintf(f, "NO P4/S40/A39[0]/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A37[1]));
    fprintf(f, "NO P5/S50/L41 %zu\n", (size_t)offsetof(af_t_S50, f_L41));
    fprintf(f, "NO P5/S50/L42 %zu\n", (size_t)offsetof(af_t_S50, f_L42));
    fprintf(f, "NO P5/S50/S46/L43 %zu\n", (size_t)offsetof(af_t_S50, f_S46.f_L43));
    fprintf(f, "NO P5/S50/S46/A45[0]/L44 %zu\n", (size_t)offsetof(af_t_S50, f_S46.f_A45[0]));
    fprintf(f, "NO P5/S50/S46/A45[1]/L44 %zu\n", (size_t)offsetof(af_t_S50, f_S46.f_A45[1]));
    fprintf(f, "NO P5/S50/L47 %zu\n", (size_t)offsetof(af_t_S50, f_L47));
    fprintf(f, "NO P5/S50/A49[0]/L48 %zu\n", (size_t)offsetof(af_t_S50, f_A49[0]));
    fprintf(f, "NO P6/S53/L51 %zu\n", (size_t)offsetof(af_t_S53, f_L51));
    fprintf(f, "NO P6/S53/L52 %zu\n", (size_t)offsetof(af_t_S53, f_L52));
    fprintf(f, "NO P8/S62/L55 %zu\n", (size_t)offsetof(af_t_S62, f_L55));
    fprintf(f, "NO P8/S62/L56 %zu\n", (size_t)offsetof(af_t_S62, f_L56));
    fprintf(f, "NO P8/S62/L57 %zu\n", (size_t)offsetof(af_t_S62, f_L57));
    fprintf(f, "NO P8/S62/L58 %zu\n", (size_t)offsetof(af_t_S62, f_L58));
    fprintf(f, "NO P8/S62/S61/S60/L59 %zu\n", (size_t)offsetof(af_t_S62, f_S61.f_S60.f_L59));
    fprintf(f, "NO RET/S73/A64[0]/L63 %zu\n", (size_t)offsetof(af_t_S73, f_A64[0]));
    fprintf(f, "NO RET/S73/A64[1]/L63 %zu\n", (size_t)offsetof(af_t_S73, f_A64[1]));
    fprintf(f, "NO RET/S73/A64[2]/L63 %zu\n", (size_t)offsetof(af_t_S73, f_A64[2]));
    fprintf(f, "NO RET/S73/A66[0]/L65 %zu\n", (size_t)offsetof(af_t_S73, f_A66[0]));
    fprintf(f, "NO RET/S73/A66[1]/L65 %zu\n", (size_t)offsetof(af_t_S73, f_A66[1]));
    fprintf(f, "NO RET/S73/L67 %zu\n", (size_t)offsetof(af_t_S73, f_L67));
    fprintf(f, "NO RET/S73/L68 %zu\n", (size_t)offsetof(af_t_S73, f_L68));
    fprintf(f, "NO RET/S73/A70[0]/L69 %zu\n", (size_t)offsetof(af_t_S73, f_A70[0]));
    fprintf(f, "NO RET/S73/A70[1]/L69 %zu\n", (size_t)offsetof(af_t_S73, f_A70[1]));
    fprintf(f, "NO RET/S73/A70[2]/L69 %zu\n", (size_t)offsetof(af_t_S73, f_A70[2]));
    fprintf(f, "NO RET/S73/A70[3]/L69 %zu\n", (size_t)offsetof(af_t_S73, f_A70[3]));
    fprintf(f, "NO RET/S73/A72[0]/L71 %zu\n", (size_t)offsetof(af_t_S73, f_A72[0]));
    fprintf(f, "NO RET/S73/A72[1]/L71 %zu\n", (size_t)offsetof(af_t_S73, f_A72[1]));
    fprintf(f, "NO RET/S73/A72[2]/L71 %zu\n", (size_t)offsetof(af_t_S73, f_A72[2]));
    fprintf(f, "NO RET/S73/A72[3]/L71 %zu\n", (size_t)offsetof(af_t_S73, f_A72[3]));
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
    af_r.f_A64[0] = (uint64_t)((p_P8.f_L56) + (2));
    af_r.f_A64[1] = (uint64_t)((p_P3.f_A24[0]) + (p_P8.f_L58));
    af_r.f_A64[2] = (uint64_t)((p_P3.f_A22[1].f_L20) + (p_P4.f_A39[0].f_A35[0]));
    af_r.f_A66[0] = (double)(p_P3.f_A22[2].f_L19);
    af_r.f_A66[1] = (double)((p_P5.f_L47) + (3));
    af_r.f_L67 = (uint64_t)((p_P6.f_L51) + (2));
    af_r.f_L68 = (double)(p_P0.f_S5.f_A3[1]);
    af_r.f_A70[0] = (float)(p_P8.f_S61.f_S60.f_L59);
    af_r.f_A70[1] = (float)((p_P4.f_A39[0].f_A33[2]) + (3));
    af_r.f_A70[2] = (float)((p_P1.f_L10) + (p_P8.f_L58));
    af_r.f_A70[3] = (float)(p_P3.f_A22[1].f_L19);
    af_r.f_A72[0] = (int32_t)((p_P4.f_A39[0].f_A37[0]) + (p_P5.f_L47));
    af_r.f_A72[1] = (int32_t)(p_P5.f_L42);
    af_r.f_A72[2] = (int32_t)((p_P7) + (3));
    af_r.f_A72[3] = (int32_t)(p_P8.f_L55);
    return af_r;
}
