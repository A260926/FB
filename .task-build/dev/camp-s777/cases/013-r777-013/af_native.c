/* AUTO-GENERATED native unit for case r777-013. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S56 %zu %u\n", (size_t)sizeof(af_t_S56), (unsigned)_Alignof(af_t_S56));
    fprintf(f, "NL S51 %zu %u\n", (size_t)sizeof(af_t_S51), (unsigned)_Alignof(af_t_S51));
    fprintf(f, "NL S44 %zu %u\n", (size_t)sizeof(af_t_S44), (unsigned)_Alignof(af_t_S44));
    fprintf(f, "NL S54 %zu %u\n", (size_t)sizeof(af_t_S54), (unsigned)_Alignof(af_t_S54));
    fprintf(f, "NL S81 %zu %u\n", (size_t)sizeof(af_t_S81), (unsigned)_Alignof(af_t_S81));
    fprintf(f, "NL S62 %zu %u\n", (size_t)sizeof(af_t_S62), (unsigned)_Alignof(af_t_S62));
    fprintf(f, "NL S80 %zu %u\n", (size_t)sizeof(af_t_S80), (unsigned)_Alignof(af_t_S80));
    fprintf(f, "NL S68 %zu %u\n", (size_t)sizeof(af_t_S68), (unsigned)_Alignof(af_t_S68));
    fprintf(f, "NL S78 %zu %u\n", (size_t)sizeof(af_t_S78), (unsigned)_Alignof(af_t_S78));
    fprintf(f, "NL S93 %zu %u\n", (size_t)sizeof(af_t_S93), (unsigned)_Alignof(af_t_S93));
    fprintf(f, "NO P2/S15/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S15, f_A3[0]));
    fprintf(f, "NO P2/S15/S13/L4 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_L4));
    fprintf(f, "NO P2/S15/S13/L5 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_L5));
    fprintf(f, "NO P2/S15/S13/S10/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_S10.f_A7[0]));
    fprintf(f, "NO P2/S15/S13/S10/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_S10.f_A7[1]));
    fprintf(f, "NO P2/S15/S13/S10/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_S10.f_A7[2]));
    fprintf(f, "NO P2/S15/S13/S10/L8 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_S10.f_L8));
    fprintf(f, "NO P2/S15/S13/S10/L9 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_S10.f_L9));
    fprintf(f, "NO P2/S15/S13/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S15, f_S13.f_A12[0]));
    fprintf(f, "NO P2/S15/L14 %zu\n", (size_t)offsetof(af_t_S15, f_L14));
    fprintf(f, "NO P3/S18/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0]));
    fprintf(f, "NO P3/S18/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[1]));
    fprintf(f, "NO P3/S18/A17[2]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[2]));
    fprintf(f, "NO P3/S18/A17[3]/L16 %zu\n", (size_t)offsetof(af_t_S18, f_A17[3]));
    fprintf(f, "NO P5/S21/L20 %zu\n", (size_t)offsetof(af_t_S21, f_L20));
    fprintf(f, "NO P6/S28/L22 %zu\n", (size_t)offsetof(af_t_S28, f_L22));
    fprintf(f, "NO P6/S28/A26[0]/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S28, f_A26[0].f_A24[0]));
    fprintf(f, "NO P6/S28/A26[1]/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S28, f_A26[1].f_A24[0]));
    fprintf(f, "NO P6/S28/A26[2]/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S28, f_A26[2].f_A24[0]));
    fprintf(f, "NO P6/S28/A26[3]/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S28, f_A26[3].f_A24[0]));
    fprintf(f, "NO P6/S28/L27 %zu\n", (size_t)offsetof(af_t_S28, f_L27));
    fprintf(f, "NO P8/S36/L30 %zu\n", (size_t)offsetof(af_t_S36, f_L30));
    fprintf(f, "NO P8/S36/L31 %zu\n", (size_t)offsetof(af_t_S36, f_L31));
    fprintf(f, "NO P8/S36/L32 %zu\n", (size_t)offsetof(af_t_S36, f_L32));
    fprintf(f, "NO P8/S36/L33 %zu\n", (size_t)offsetof(af_t_S36, f_L33));
    fprintf(f, "NO P8/S36/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[0]));
    fprintf(f, "NO P8/S36/A35[1]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[1]));
    fprintf(f, "NO P8/S36/A35[2]/L34 %zu\n", (size_t)offsetof(af_t_S36, f_A35[2]));
    fprintf(f, "NO P9/S39/S38/L37 %zu\n", (size_t)offsetof(af_t_S39, f_S38.f_L37));
    fprintf(f, "NO P10/S56/S51/S44/A41[0]/L40 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_S44.f_A41[0]));
    fprintf(f, "NO P10/S56/S51/S44/A41[1]/L40 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_S44.f_A41[1]));
    fprintf(f, "NO P10/S56/S51/S44/A41[2]/L40 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_S44.f_A41[2]));
    fprintf(f, "NO P10/S56/S51/S44/A41[3]/L40 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_S44.f_A41[3]));
    fprintf(f, "NO P10/S56/S51/S44/A43[0]/L42 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_S44.f_A43[0]));
    fprintf(f, "NO P10/S56/S51/S44/A43[1]/L42 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_S44.f_A43[1]));
    fprintf(f, "NO P10/S56/S51/S44/A43[2]/L42 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_S44.f_A43[2]));
    fprintf(f, "NO P10/S56/S51/S44/A43[3]/L42 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_S44.f_A43[3]));
    fprintf(f, "NO P10/S56/S51/L45 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_L45));
    fprintf(f, "NO P10/S56/S51/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_A47[0]));
    fprintf(f, "NO P10/S56/S51/A47[1]/L46 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_A47[1]));
    fprintf(f, "NO P10/S56/S51/A47[2]/L46 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_A47[2]));
    fprintf(f, "NO P10/S56/S51/A47[3]/L46 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_A47[3]));
    fprintf(f, "NO P10/S56/S51/L48 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_L48));
    fprintf(f, "NO P10/S56/S51/A50[0]/L49 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_A50[0]));
    fprintf(f, "NO P10/S56/S51/A50[1]/L49 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_A50[1]));
    fprintf(f, "NO P10/S56/S51/A50[2]/L49 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_A50[2]));
    fprintf(f, "NO P10/S56/S51/A50[3]/L49 %zu\n", (size_t)offsetof(af_t_S56, f_S51.f_A50[3]));
    fprintf(f, "NO P10/S56/A55[0]/S54/A53[0]/L52 %zu\n", (size_t)offsetof(af_t_S56, f_A55[0].f_A53[0]));
    fprintf(f, "NO P10/S56/A55[0]/S54/A53[1]/L52 %zu\n", (size_t)offsetof(af_t_S56, f_A55[0].f_A53[1]));
    fprintf(f, "NO P10/S56/A55[1]/S54/A53[0]/L52 %zu\n", (size_t)offsetof(af_t_S56, f_A55[1].f_A53[0]));
    fprintf(f, "NO P10/S56/A55[1]/S54/A53[1]/L52 %zu\n", (size_t)offsetof(af_t_S56, f_A55[1].f_A53[1]));
    fprintf(f, "NO P10/S56/A55[2]/S54/A53[0]/L52 %zu\n", (size_t)offsetof(af_t_S56, f_A55[2].f_A53[0]));
    fprintf(f, "NO P10/S56/A55[2]/S54/A53[1]/L52 %zu\n", (size_t)offsetof(af_t_S56, f_A55[2].f_A53[1]));
    fprintf(f, "NO P11/S81/S62/L57 %zu\n", (size_t)offsetof(af_t_S81, f_S62.f_L57));
    fprintf(f, "NO P11/S81/S62/L58 %zu\n", (size_t)offsetof(af_t_S81, f_S62.f_L58));
    fprintf(f, "NO P11/S81/S62/L59 %zu\n", (size_t)offsetof(af_t_S81, f_S62.f_L59));
    fprintf(f, "NO P11/S81/S62/L60 %zu\n", (size_t)offsetof(af_t_S81, f_S62.f_L60));
    fprintf(f, "NO P11/S81/S62/L61 %zu\n", (size_t)offsetof(af_t_S81, f_S62.f_L61));
    fprintf(f, "NO P11/S81/A64[0]/L63 %zu\n", (size_t)offsetof(af_t_S81, f_A64[0]));
    fprintf(f, "NO P11/S81/A64[1]/L63 %zu\n", (size_t)offsetof(af_t_S81, f_A64[1]));
    fprintf(f, "NO P11/S81/L65 %zu\n", (size_t)offsetof(af_t_S81, f_L65));
    fprintf(f, "NO P11/S81/S80/L66 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_L66));
    fprintf(f, "NO P11/S81/S80/S68/L67 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S68.f_L67));
    fprintf(f, "NO P11/S81/S80/A70[0]/L69 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_A70[0]));
    fprintf(f, "NO P11/S81/S80/S78/A72[0]/L71 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A72[0]));
    fprintf(f, "NO P11/S81/S80/S78/A72[1]/L71 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A72[1]));
    fprintf(f, "NO P11/S81/S80/S78/A72[2]/L71 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A72[2]));
    fprintf(f, "NO P11/S81/S80/S78/A74[0]/L73 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A74[0]));
    fprintf(f, "NO P11/S81/S80/S78/A74[1]/L73 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A74[1]));
    fprintf(f, "NO P11/S81/S80/S78/A74[2]/L73 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A74[2]));
    fprintf(f, "NO P11/S81/S80/S78/A74[3]/L73 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A74[3]));
    fprintf(f, "NO P11/S81/S80/S78/L75 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_L75));
    fprintf(f, "NO P11/S81/S80/S78/A77[0]/L76 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A77[0]));
    fprintf(f, "NO P11/S81/S80/S78/A77[1]/L76 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_S78.f_A77[1]));
    fprintf(f, "NO P11/S81/S80/L79 %zu\n", (size_t)offsetof(af_t_S81, f_S80.f_L79));
    fprintf(f, "NO RET/S93/A83[0]/L82 %zu\n", (size_t)offsetof(af_t_S93, f_A83[0]));
    fprintf(f, "NO RET/S93/A85[0]/L84 %zu\n", (size_t)offsetof(af_t_S93, f_A85[0]));
    fprintf(f, "NO RET/S93/L86 %zu\n", (size_t)offsetof(af_t_S93, f_L86));
    fprintf(f, "NO RET/S93/A88[0]/L87 %zu\n", (size_t)offsetof(af_t_S93, f_A88[0]));
    fprintf(f, "NO RET/S93/A90[0]/L89 %zu\n", (size_t)offsetof(af_t_S93, f_A90[0]));
    fprintf(f, "NO RET/S93/A92[0]/L91 %zu\n", (size_t)offsetof(af_t_S93, f_A92[0]));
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
af_arg_P11_t af_obs_P11;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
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
    af_obs_P11 = p_P11;
    af_R_t af_r;
    af_r.f_A83[0] = (float)((p_P6.f_L27) + (p_P2.f_S13.f_S10.f_L8));
    af_r.f_A85[0] = (int32_t)(p_P10.f_S51.f_A50[2]);
    af_r.f_L86 = (int32_t)(p_P10.f_S51.f_A50[2]);
    af_r.f_A88[0] = (float)((p_P11.f_S62.f_L57) + (1));
    af_r.f_A90[0] = (float)((p_P9.f_S38.f_L37) + (1));
    af_r.f_A92[0] = (uint16_t)((p_P11.f_S62.f_L61) + (p_P3.f_A17[0]));
    return af_r;
}
