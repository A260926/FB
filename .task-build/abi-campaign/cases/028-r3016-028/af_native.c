/* AUTO-GENERATED native unit for case r3016-028. */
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
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S37 %zu %u\n", (size_t)sizeof(af_t_S37), (unsigned)_Alignof(af_t_S37));
    fprintf(f, "NL S32 %zu %u\n", (size_t)sizeof(af_t_S32), (unsigned)_Alignof(af_t_S32));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NL S76 %zu %u\n", (size_t)sizeof(af_t_S76), (unsigned)_Alignof(af_t_S76));
    fprintf(f, "NL S52 %zu %u\n", (size_t)sizeof(af_t_S52), (unsigned)_Alignof(af_t_S52));
    fprintf(f, "NL S63 %zu %u\n", (size_t)sizeof(af_t_S63), (unsigned)_Alignof(af_t_S63));
    fprintf(f, "NL S62 %zu %u\n", (size_t)sizeof(af_t_S62), (unsigned)_Alignof(af_t_S62));
    fprintf(f, "NL S75 %zu %u\n", (size_t)sizeof(af_t_S75), (unsigned)_Alignof(af_t_S75));
    fprintf(f, "NL S73 %zu %u\n", (size_t)sizeof(af_t_S73), (unsigned)_Alignof(af_t_S73));
    fprintf(f, "NL S84 %zu %u\n", (size_t)sizeof(af_t_S84), (unsigned)_Alignof(af_t_S84));
    fprintf(f, "NL S80 %zu %u\n", (size_t)sizeof(af_t_S80), (unsigned)_Alignof(af_t_S80));
    fprintf(f, "NL S92 %zu %u\n", (size_t)sizeof(af_t_S92), (unsigned)_Alignof(af_t_S92));
    fprintf(f, "NL S87 %zu %u\n", (size_t)sizeof(af_t_S87), (unsigned)_Alignof(af_t_S87));
    fprintf(f, "NL S90 %zu %u\n", (size_t)sizeof(af_t_S90), (unsigned)_Alignof(af_t_S90));
    fprintf(f, "NO P1/S4/L1 %zu\n", (size_t)offsetof(af_t_S4, f_L1));
    fprintf(f, "NO P1/S4/L2 %zu\n", (size_t)offsetof(af_t_S4, f_L2));
    fprintf(f, "NO P1/S4/L3 %zu\n", (size_t)offsetof(af_t_S4, f_L3));
    fprintf(f, "NO P3/S13/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S13, f_A7[0]));
    fprintf(f, "NO P3/S13/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S13, f_A7[1]));
    fprintf(f, "NO P3/S13/L8 %zu\n", (size_t)offsetof(af_t_S13, f_L8));
    fprintf(f, "NO P3/S13/L9 %zu\n", (size_t)offsetof(af_t_S13, f_L9));
    fprintf(f, "NO P3/S13/L10 %zu\n", (size_t)offsetof(af_t_S13, f_L10));
    fprintf(f, "NO P3/S13/S12/L11 %zu\n", (size_t)offsetof(af_t_S13, f_S12.f_L11));
    fprintf(f, "NO P4/S18/L14 %zu\n", (size_t)offsetof(af_t_S18, f_L14));
    fprintf(f, "NO P4/S18/L15 %zu\n", (size_t)offsetof(af_t_S18, f_L15));
    fprintf(f, "NO P4/S18/S17/L16 %zu\n", (size_t)offsetof(af_t_S18, f_S17.f_L16));
    fprintf(f, "NO P5/S37/S32/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_A20[0]));
    fprintf(f, "NO P5/S37/S32/A22[0]/L21 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_A22[0]));
    fprintf(f, "NO P5/S37/S32/A22[1]/L21 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_A22[1]));
    fprintf(f, "NO P5/S37/S32/A22[2]/L21 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_A22[2]));
    fprintf(f, "NO P5/S37/S32/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_A24[0]));
    fprintf(f, "NO P5/S37/S32/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_A24[1]));
    fprintf(f, "NO P5/S37/S32/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_A26[0]));
    fprintf(f, "NO P5/S37/S32/S31/L27 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_S31.f_L27));
    fprintf(f, "NO P5/S37/S32/S31/L28 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_S31.f_L28));
    fprintf(f, "NO P5/S37/S32/S31/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_S31.f_A30[0]));
    fprintf(f, "NO P5/S37/S32/S31/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_S31.f_A30[1]));
    fprintf(f, "NO P5/S37/S32/S31/A30[2]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_S32.f_S31.f_A30[2]));
    fprintf(f, "NO P5/S37/L33 %zu\n", (size_t)offsetof(af_t_S37, f_L33));
    fprintf(f, "NO P5/S37/L34 %zu\n", (size_t)offsetof(af_t_S37, f_L34));
    fprintf(f, "NO P5/S37/A36[0]/L35 %zu\n", (size_t)offsetof(af_t_S37, f_A36[0]));
    fprintf(f, "NO P5/S37/A36[1]/L35 %zu\n", (size_t)offsetof(af_t_S37, f_A36[1]));
    fprintf(f, "NO P5/S37/A36[2]/L35 %zu\n", (size_t)offsetof(af_t_S37, f_A36[2]));
    fprintf(f, "NO P5/S37/A36[3]/L35 %zu\n", (size_t)offsetof(af_t_S37, f_A36[3]));
    fprintf(f, "NO P6/S43/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S43, f_A39[0]));
    fprintf(f, "NO P6/S43/A39[1]/L38 %zu\n", (size_t)offsetof(af_t_S43, f_A39[1]));
    fprintf(f, "NO P6/S43/L40 %zu\n", (size_t)offsetof(af_t_S43, f_L40));
    fprintf(f, "NO P6/S43/L41 %zu\n", (size_t)offsetof(af_t_S43, f_L41));
    fprintf(f, "NO P6/S43/L42 %zu\n", (size_t)offsetof(af_t_S43, f_L42));
    fprintf(f, "NO P9/S76/S52/L46 %zu\n", (size_t)offsetof(af_t_S76, f_S52.f_L46));
    fprintf(f, "NO P9/S76/S52/L47 %zu\n", (size_t)offsetof(af_t_S76, f_S52.f_L47));
    fprintf(f, "NO P9/S76/S52/L48 %zu\n", (size_t)offsetof(af_t_S76, f_S52.f_L48));
    fprintf(f, "NO P9/S76/S52/L49 %zu\n", (size_t)offsetof(af_t_S76, f_S52.f_L49));
    fprintf(f, "NO P9/S76/S52/A51[0]/L50 %zu\n", (size_t)offsetof(af_t_S76, f_S52.f_A51[0]));
    fprintf(f, "NO P9/S76/A54[0]/L53 %zu\n", (size_t)offsetof(af_t_S76, f_A54[0]));
    fprintf(f, "NO P9/S76/A54[1]/L53 %zu\n", (size_t)offsetof(af_t_S76, f_A54[1]));
    fprintf(f, "NO P9/S76/S63/S62/A56[0]/L55 %zu\n", (size_t)offsetof(af_t_S76, f_S63.f_S62.f_A56[0]));
    fprintf(f, "NO P9/S76/S63/S62/L57 %zu\n", (size_t)offsetof(af_t_S76, f_S63.f_S62.f_L57));
    fprintf(f, "NO P9/S76/S63/S62/A59[0]/L58 %zu\n", (size_t)offsetof(af_t_S76, f_S63.f_S62.f_A59[0]));
    fprintf(f, "NO P9/S76/S63/S62/A59[1]/L58 %zu\n", (size_t)offsetof(af_t_S76, f_S63.f_S62.f_A59[1]));
    fprintf(f, "NO P9/S76/S63/S62/A59[2]/L58 %zu\n", (size_t)offsetof(af_t_S76, f_S63.f_S62.f_A59[2]));
    fprintf(f, "NO P9/S76/S63/S62/A61[0]/L60 %zu\n", (size_t)offsetof(af_t_S76, f_S63.f_S62.f_A61[0]));
    fprintf(f, "NO P9/S76/S75/L64 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_L64));
    fprintf(f, "NO P9/S76/S75/L65 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_L65));
    fprintf(f, "NO P9/S76/S75/S73/A67[0]/L66 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_S73.f_A67[0]));
    fprintf(f, "NO P9/S76/S75/S73/A67[1]/L66 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_S73.f_A67[1]));
    fprintf(f, "NO P9/S76/S75/S73/L68 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_S73.f_L68));
    fprintf(f, "NO P9/S76/S75/S73/L69 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_S73.f_L69));
    fprintf(f, "NO P9/S76/S75/S73/A71[0]/L70 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_S73.f_A71[0]));
    fprintf(f, "NO P9/S76/S75/S73/A71[1]/L70 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_S73.f_A71[1]));
    fprintf(f, "NO P9/S76/S75/S73/L72 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_S73.f_L72));
    fprintf(f, "NO P9/S76/S75/L74 %zu\n", (size_t)offsetof(af_t_S76, f_S75.f_L74));
    fprintf(f, "NO P11/S84/L78 %zu\n", (size_t)offsetof(af_t_S84, f_L78));
    fprintf(f, "NO P11/S84/S80/L79 %zu\n", (size_t)offsetof(af_t_S84, f_S80.f_L79));
    fprintf(f, "NO P11/S84/A82[0]/L81 %zu\n", (size_t)offsetof(af_t_S84, f_A82[0]));
    fprintf(f, "NO P11/S84/A82[1]/L81 %zu\n", (size_t)offsetof(af_t_S84, f_A82[1]));
    fprintf(f, "NO P11/S84/L83 %zu\n", (size_t)offsetof(af_t_S84, f_L83));
    fprintf(f, "NO RET/S92/S87/L85 %zu\n", (size_t)offsetof(af_t_S92, f_S87.f_L85));
    fprintf(f, "NO RET/S92/S87/L86 %zu\n", (size_t)offsetof(af_t_S92, f_S87.f_L86));
    fprintf(f, "NO RET/S92/S90/L88 %zu\n", (size_t)offsetof(af_t_S92, f_S90.f_L88));
    fprintf(f, "NO RET/S92/S90/L89 %zu\n", (size_t)offsetof(af_t_S92, f_S90.f_L89));
    fprintf(f, "NO RET/S92/L91 %zu\n", (size_t)offsetof(af_t_S92, f_L91));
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
    af_r.f_S87.f_L85 = (uint16_t)(p_P5.f_S32.f_S31.f_L28);
    af_r.f_S87.f_L86 = (int8_t)((p_P11.f_S80.f_L79) + (3));
    af_r.f_S90.f_L88 = (int32_t)(p_P10);
    af_r.f_S90.f_L89 = (int8_t)((p_P11.f_S80.f_L79) + (3));
    af_r.f_L91 = (int32_t)(p_P9.f_S75.f_S73.f_A67[1]);
    return af_r;
}
