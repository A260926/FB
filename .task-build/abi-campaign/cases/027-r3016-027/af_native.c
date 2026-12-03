/* AUTO-GENERATED native unit for case r3016-027. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S32 %zu %u\n", (size_t)sizeof(af_t_S32), (unsigned)_Alignof(af_t_S32));
    fprintf(f, "NL S40 %zu %u\n", (size_t)sizeof(af_t_S40), (unsigned)_Alignof(af_t_S40));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S48 %zu %u\n", (size_t)sizeof(af_t_S48), (unsigned)_Alignof(af_t_S48));
    fprintf(f, "NL S65 %zu %u\n", (size_t)sizeof(af_t_S65), (unsigned)_Alignof(af_t_S65));
    fprintf(f, "NL S56 %zu %u\n", (size_t)sizeof(af_t_S56), (unsigned)_Alignof(af_t_S56));
    fprintf(f, "NL S62 %zu %u\n", (size_t)sizeof(af_t_S62), (unsigned)_Alignof(af_t_S62));
    fprintf(f, "NL S68 %zu %u\n", (size_t)sizeof(af_t_S68), (unsigned)_Alignof(af_t_S68));
    fprintf(f, "NL S72 %zu %u\n", (size_t)sizeof(af_t_S72), (unsigned)_Alignof(af_t_S72));
    fprintf(f, "NO P0/S26/L0 %zu\n", (size_t)offsetof(af_t_S26, f_L0));
    fprintf(f, "NO P0/S26/L1 %zu\n", (size_t)offsetof(af_t_S26, f_L1));
    fprintf(f, "NO P0/S26/S25/L2 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_L2));
    fprintf(f, "NO P0/S26/S25/S12/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A4[0]));
    fprintf(f, "NO P0/S26/S25/S12/A4[1]/L3 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A4[1]));
    fprintf(f, "NO P0/S26/S25/S12/A4[2]/L3 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A4[2]));
    fprintf(f, "NO P0/S26/S25/S12/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A6[0]));
    fprintf(f, "NO P0/S26/S25/S12/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A8[0]));
    fprintf(f, "NO P0/S26/S25/S12/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A8[1]));
    fprintf(f, "NO P0/S26/S25/S12/A8[2]/L7 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A8[2]));
    fprintf(f, "NO P0/S26/S25/S12/A8[3]/L7 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A8[3]));
    fprintf(f, "NO P0/S26/S25/S12/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_A10[0]));
    fprintf(f, "NO P0/S26/S25/S12/L11 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S12.f_L11));
    fprintf(f, "NO P0/S26/S25/L13 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_L13));
    fprintf(f, "NO P0/S26/S25/S22/L14 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S22.f_L14));
    fprintf(f, "NO P0/S26/S25/S22/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S22.f_A16[0]));
    fprintf(f, "NO P0/S26/S25/S22/A16[1]/L15 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S22.f_A16[1]));
    fprintf(f, "NO P0/S26/S25/S22/A16[2]/L15 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S22.f_A16[2]));
    fprintf(f, "NO P0/S26/S25/S22/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S22.f_A18[0]));
    fprintf(f, "NO P0/S26/S25/S22/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S22.f_A20[0]));
    fprintf(f, "NO P0/S26/S25/S22/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S22.f_A20[1]));
    fprintf(f, "NO P0/S26/S25/S22/L21 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_S22.f_L21));
    fprintf(f, "NO P0/S26/S25/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_A24[0]));
    fprintf(f, "NO P0/S26/S25/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S26, f_S25.f_A24[1]));
    fprintf(f, "NO P3/S32/L29 %zu\n", (size_t)offsetof(af_t_S32, f_L29));
    fprintf(f, "NO P3/S32/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S32, f_A31[0]));
    fprintf(f, "NO P3/S32/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S32, f_A31[1]));
    fprintf(f, "NO P3/S32/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S32, f_A31[2]));
    fprintf(f, "NO P5/S40/L34 %zu\n", (size_t)offsetof(af_t_S40, f_L34));
    fprintf(f, "NO P5/S40/S36/L35 %zu\n", (size_t)offsetof(af_t_S40, f_S36.f_L35));
    fprintf(f, "NO P5/S40/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S40, f_A38[0]));
    fprintf(f, "NO P5/S40/A38[1]/L37 %zu\n", (size_t)offsetof(af_t_S40, f_A38[1]));
    fprintf(f, "NO P5/S40/L39 %zu\n", (size_t)offsetof(af_t_S40, f_L39));
    fprintf(f, "NO P8/S48/L43 %zu\n", (size_t)offsetof(af_t_S48, f_L43));
    fprintf(f, "NO P8/S48/L44 %zu\n", (size_t)offsetof(af_t_S48, f_L44));
    fprintf(f, "NO P8/S48/L45 %zu\n", (size_t)offsetof(af_t_S48, f_L45));
    fprintf(f, "NO P8/S48/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S48, f_A47[0]));
    fprintf(f, "NO P8/S48/A47[1]/L46 %zu\n", (size_t)offsetof(af_t_S48, f_A47[1]));
    fprintf(f, "NO P9/S65/L49 %zu\n", (size_t)offsetof(af_t_S65, f_L49));
    fprintf(f, "NO P9/S65/S56/L50 %zu\n", (size_t)offsetof(af_t_S65, f_S56.f_L50));
    fprintf(f, "NO P9/S65/S56/L51 %zu\n", (size_t)offsetof(af_t_S65, f_S56.f_L51));
    fprintf(f, "NO P9/S65/S56/L52 %zu\n", (size_t)offsetof(af_t_S65, f_S56.f_L52));
    fprintf(f, "NO P9/S65/S56/L53 %zu\n", (size_t)offsetof(af_t_S65, f_S56.f_L53));
    fprintf(f, "NO P9/S65/S56/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S65, f_S56.f_A55[0]));
    fprintf(f, "NO P9/S65/S56/A55[1]/L54 %zu\n", (size_t)offsetof(af_t_S65, f_S56.f_A55[1]));
    fprintf(f, "NO P9/S65/S56/A55[2]/L54 %zu\n", (size_t)offsetof(af_t_S65, f_S56.f_A55[2]));
    fprintf(f, "NO P9/S65/S56/A55[3]/L54 %zu\n", (size_t)offsetof(af_t_S65, f_S56.f_A55[3]));
    fprintf(f, "NO P9/S65/S62/A58[0]/L57 %zu\n", (size_t)offsetof(af_t_S65, f_S62.f_A58[0]));
    fprintf(f, "NO P9/S65/S62/L59 %zu\n", (size_t)offsetof(af_t_S65, f_S62.f_L59));
    fprintf(f, "NO P9/S65/S62/L60 %zu\n", (size_t)offsetof(af_t_S65, f_S62.f_L60));
    fprintf(f, "NO P9/S65/S62/L61 %zu\n", (size_t)offsetof(af_t_S65, f_S62.f_L61));
    fprintf(f, "NO P9/S65/L63 %zu\n", (size_t)offsetof(af_t_S65, f_L63));
    fprintf(f, "NO P9/S65/L64 %zu\n", (size_t)offsetof(af_t_S65, f_L64));
    fprintf(f, "NO P10/S68/A67[0]/L66 %zu\n", (size_t)offsetof(af_t_S68, f_A67[0]));
    fprintf(f, "NO P10/S68/A67[1]/L66 %zu\n", (size_t)offsetof(af_t_S68, f_A67[1]));
    fprintf(f, "NO P10/S68/A67[2]/L66 %zu\n", (size_t)offsetof(af_t_S68, f_A67[2]));
    fprintf(f, "NO P10/S68/A67[3]/L66 %zu\n", (size_t)offsetof(af_t_S68, f_A67[3]));
    fprintf(f, "NO P11/S72/L69 %zu\n", (size_t)offsetof(af_t_S72, f_L69));
    fprintf(f, "NO P11/S72/L70 %zu\n", (size_t)offsetof(af_t_S72, f_L70));
    fprintf(f, "NO P11/S72/L71 %zu\n", (size_t)offsetof(af_t_S72, f_L71));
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
    af_r = (uint64_t)((p_P11.f_L71) + (p_P11.f_L71));
    return af_r;
}
