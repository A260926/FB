/* AUTO-GENERATED native unit for case r12345-022. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S44 %zu %u\n", (size_t)sizeof(af_t_S44), (unsigned)_Alignof(af_t_S44));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S57 %zu %u\n", (size_t)sizeof(af_t_S57), (unsigned)_Alignof(af_t_S57));
    fprintf(f, "NL S49 %zu %u\n", (size_t)sizeof(af_t_S49), (unsigned)_Alignof(af_t_S49));
    fprintf(f, "NL S67 %zu %u\n", (size_t)sizeof(af_t_S67), (unsigned)_Alignof(af_t_S67));
    fprintf(f, "NL S62 %zu %u\n", (size_t)sizeof(af_t_S62), (unsigned)_Alignof(af_t_S62));
    fprintf(f, "NL S78 %zu %u\n", (size_t)sizeof(af_t_S78), (unsigned)_Alignof(af_t_S78));
    fprintf(f, "NO P0/S4/L0 %zu\n", (size_t)offsetof(af_t_S4, f_L0));
    fprintf(f, "NO P0/S4/L1 %zu\n", (size_t)offsetof(af_t_S4, f_L1));
    fprintf(f, "NO P0/S4/L2 %zu\n", (size_t)offsetof(af_t_S4, f_L2));
    fprintf(f, "NO P0/S4/L3 %zu\n", (size_t)offsetof(af_t_S4, f_L3));
    fprintf(f, "NO P1/S10/L5 %zu\n", (size_t)offsetof(af_t_S10, f_L5));
    fprintf(f, "NO P1/S10/L6 %zu\n", (size_t)offsetof(af_t_S10, f_L6));
    fprintf(f, "NO P1/S10/A9[0]/S8/L7 %zu\n", (size_t)offsetof(af_t_S10, f_A9[0].f_L7));
    fprintf(f, "NO P3/S21/A20[0]/S19/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A13[0]));
    fprintf(f, "NO P3/S21/A20[0]/S19/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A13[1]));
    fprintf(f, "NO P3/S21/A20[0]/S19/A13[2]/L12 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A13[2]));
    fprintf(f, "NO P3/S21/A20[0]/S19/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A15[0]));
    fprintf(f, "NO P3/S21/A20[0]/S19/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A15[1]));
    fprintf(f, "NO P3/S21/A20[0]/S19/A15[2]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A15[2]));
    fprintf(f, "NO P3/S21/A20[0]/S19/A15[3]/L14 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A15[3]));
    fprintf(f, "NO P3/S21/A20[0]/S19/L16 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_L16));
    fprintf(f, "NO P3/S21/A20[0]/S19/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A18[0]));
    fprintf(f, "NO P3/S21/A20[0]/S19/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S21, f_A20[0].f_A18[1]));
    fprintf(f, "NO P4/S25/L22 %zu\n", (size_t)offsetof(af_t_S25, f_L22));
    fprintf(f, "NO P4/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S25, f_A24[0]));
    fprintf(f, "NO P4/S25/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S25, f_A24[1]));
    fprintf(f, "NO P5/S34/S30/S28/L26 %zu\n", (size_t)offsetof(af_t_S34, f_S30.f_S28.f_L26));
    fprintf(f, "NO P5/S34/S30/S28/L27 %zu\n", (size_t)offsetof(af_t_S34, f_S30.f_S28.f_L27));
    fprintf(f, "NO P5/S34/S30/L29 %zu\n", (size_t)offsetof(af_t_S34, f_S30.f_L29));
    fprintf(f, "NO P5/S34/L31 %zu\n", (size_t)offsetof(af_t_S34, f_L31));
    fprintf(f, "NO P5/S34/L32 %zu\n", (size_t)offsetof(af_t_S34, f_L32));
    fprintf(f, "NO P5/S34/L33 %zu\n", (size_t)offsetof(af_t_S34, f_L33));
    fprintf(f, "NO P6/S44/L35 %zu\n", (size_t)offsetof(af_t_S44, f_L35));
    fprintf(f, "NO P6/S44/S43/S42/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A37[0]));
    fprintf(f, "NO P6/S44/S43/S42/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A37[1]));
    fprintf(f, "NO P6/S44/S43/S42/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A37[2]));
    fprintf(f, "NO P6/S44/S43/S42/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A39[0]));
    fprintf(f, "NO P6/S44/S43/S42/A39[1]/L38 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A39[1]));
    fprintf(f, "NO P6/S44/S43/S42/A39[2]/L38 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A39[2]));
    fprintf(f, "NO P6/S44/S43/S42/A39[3]/L38 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A39[3]));
    fprintf(f, "NO P6/S44/S43/S42/A41[0]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A41[0]));
    fprintf(f, "NO P6/S44/S43/S42/A41[1]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A41[1]));
    fprintf(f, "NO P6/S44/S43/S42/A41[2]/L40 %zu\n", (size_t)offsetof(af_t_S44, f_S43.f_S42.f_A41[2]));
    fprintf(f, "NO P8/S57/A50[0]/S49/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S57, f_A50[0].f_A47[0]));
    fprintf(f, "NO P8/S57/A50[0]/S49/A47[1]/L46 %zu\n", (size_t)offsetof(af_t_S57, f_A50[0].f_A47[1]));
    fprintf(f, "NO P8/S57/A50[0]/S49/A47[2]/L46 %zu\n", (size_t)offsetof(af_t_S57, f_A50[0].f_A47[2]));
    fprintf(f, "NO P8/S57/A50[0]/S49/L48 %zu\n", (size_t)offsetof(af_t_S57, f_A50[0].f_L48));
    fprintf(f, "NO P8/S57/A50[1]/S49/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S57, f_A50[1].f_A47[0]));
    fprintf(f, "NO P8/S57/A50[1]/S49/A47[1]/L46 %zu\n", (size_t)offsetof(af_t_S57, f_A50[1].f_A47[1]));
    fprintf(f, "NO P8/S57/A50[1]/S49/A47[2]/L46 %zu\n", (size_t)offsetof(af_t_S57, f_A50[1].f_A47[2]));
    fprintf(f, "NO P8/S57/A50[1]/S49/L48 %zu\n", (size_t)offsetof(af_t_S57, f_A50[1].f_L48));
    fprintf(f, "NO P8/S57/L51 %zu\n", (size_t)offsetof(af_t_S57, f_L51));
    fprintf(f, "NO P8/S57/A53[0]/L52 %zu\n", (size_t)offsetof(af_t_S57, f_A53[0]));
    fprintf(f, "NO P8/S57/A53[1]/L52 %zu\n", (size_t)offsetof(af_t_S57, f_A53[1]));
    fprintf(f, "NO P8/S57/A53[2]/L52 %zu\n", (size_t)offsetof(af_t_S57, f_A53[2]));
    fprintf(f, "NO P8/S57/A53[3]/L52 %zu\n", (size_t)offsetof(af_t_S57, f_A53[3]));
    fprintf(f, "NO P8/S57/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S57, f_A55[0]));
    fprintf(f, "NO P8/S57/A55[1]/L54 %zu\n", (size_t)offsetof(af_t_S57, f_A55[1]));
    fprintf(f, "NO P8/S57/L56 %zu\n", (size_t)offsetof(af_t_S57, f_L56));
    fprintf(f, "NO P10/S67/S62/A60[0]/L59 %zu\n", (size_t)offsetof(af_t_S67, f_S62.f_A60[0]));
    fprintf(f, "NO P10/S67/S62/A60[1]/L59 %zu\n", (size_t)offsetof(af_t_S67, f_S62.f_A60[1]));
    fprintf(f, "NO P10/S67/S62/A60[2]/L59 %zu\n", (size_t)offsetof(af_t_S67, f_S62.f_A60[2]));
    fprintf(f, "NO P10/S67/S62/A60[3]/L59 %zu\n", (size_t)offsetof(af_t_S67, f_S62.f_A60[3]));
    fprintf(f, "NO P10/S67/S62/L61 %zu\n", (size_t)offsetof(af_t_S67, f_S62.f_L61));
    fprintf(f, "NO P10/S67/L63 %zu\n", (size_t)offsetof(af_t_S67, f_L63));
    fprintf(f, "NO P10/S67/L64 %zu\n", (size_t)offsetof(af_t_S67, f_L64));
    fprintf(f, "NO P10/S67/A66[0]/L65 %zu\n", (size_t)offsetof(af_t_S67, f_A66[0]));
    fprintf(f, "NO P10/S67/A66[1]/L65 %zu\n", (size_t)offsetof(af_t_S67, f_A66[1]));
    fprintf(f, "NO P10/S67/A66[2]/L65 %zu\n", (size_t)offsetof(af_t_S67, f_A66[2]));
    fprintf(f, "NO P10/S67/A66[3]/L65 %zu\n", (size_t)offsetof(af_t_S67, f_A66[3]));
    fprintf(f, "NO RET/S78/A69[0]/L68 %zu\n", (size_t)offsetof(af_t_S78, f_A69[0]));
    fprintf(f, "NO RET/S78/A69[1]/L68 %zu\n", (size_t)offsetof(af_t_S78, f_A69[1]));
    fprintf(f, "NO RET/S78/A69[2]/L68 %zu\n", (size_t)offsetof(af_t_S78, f_A69[2]));
    fprintf(f, "NO RET/S78/A71[0]/L70 %zu\n", (size_t)offsetof(af_t_S78, f_A71[0]));
    fprintf(f, "NO RET/S78/A71[1]/L70 %zu\n", (size_t)offsetof(af_t_S78, f_A71[1]));
    fprintf(f, "NO RET/S78/L72 %zu\n", (size_t)offsetof(af_t_S78, f_L72));
    fprintf(f, "NO RET/S78/L73 %zu\n", (size_t)offsetof(af_t_S78, f_L73));
    fprintf(f, "NO RET/S78/A75[0]/L74 %zu\n", (size_t)offsetof(af_t_S78, f_A75[0]));
    fprintf(f, "NO RET/S78/A75[1]/L74 %zu\n", (size_t)offsetof(af_t_S78, f_A75[1]));
    fprintf(f, "NO RET/S78/A75[2]/L74 %zu\n", (size_t)offsetof(af_t_S78, f_A75[2]));
    fprintf(f, "NO RET/S78/A75[3]/L74 %zu\n", (size_t)offsetof(af_t_S78, f_A75[3]));
    fprintf(f, "NO RET/S78/A77[0]/L76 %zu\n", (size_t)offsetof(af_t_S78, f_A77[0]));
    fprintf(f, "NO RET/S78/A77[1]/L76 %zu\n", (size_t)offsetof(af_t_S78, f_A77[1]));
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
    af_r.f_A69[0] = (uint64_t)(p_P6.f_S43.f_S42.f_A41[0]);
    af_r.f_A69[1] = (uint64_t)((p_P4.f_L22) + (3));
    af_r.f_A69[2] = (uint64_t)(p_P8.f_A50[0].f_L48);
    af_r.f_A71[0] = (double)(p_P0.f_L2);
    af_r.f_A71[1] = (double)(p_P10.f_S62.f_A60[2]);
    af_r.f_L72 = (uint64_t)(p_P5.f_L31);
    af_r.f_L73 = (double)((p_P3.f_A20[0].f_A13[0]) + (p_P5.f_L31));
    af_r.f_A75[0] = (float)((p_P8.f_A53[1]) + (p_P8.f_A55[1]));
    af_r.f_A75[1] = (float)((p_P4.f_A24[1]) + (p_P8.f_A53[1]));
    af_r.f_A75[2] = (float)((p_P6.f_S43.f_S42.f_A37[2]) + (1));
    af_r.f_A75[3] = (float)(p_P10.f_S62.f_A60[2]);
    af_r.f_A77[0] = (int32_t)(p_P3.f_A20[0].f_A18[1]);
    af_r.f_A77[1] = (int32_t)(p_P3.f_A20[0].f_A18[1]);
    return af_r;
}
