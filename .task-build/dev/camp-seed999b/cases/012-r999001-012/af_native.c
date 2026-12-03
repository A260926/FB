/* AUTO-GENERATED native unit for case r999001-012. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S24 %zu %u\n", (size_t)sizeof(af_t_S24), (unsigned)_Alignof(af_t_S24));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S13 %zu %u\n", (size_t)sizeof(af_t_S13), (unsigned)_Alignof(af_t_S13));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S40 %zu %u\n", (size_t)sizeof(af_t_S40), (unsigned)_Alignof(af_t_S40));
    fprintf(f, "NL S66 %zu %u\n", (size_t)sizeof(af_t_S66), (unsigned)_Alignof(af_t_S66));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S51 %zu %u\n", (size_t)sizeof(af_t_S51), (unsigned)_Alignof(af_t_S51));
    fprintf(f, "NL S65 %zu %u\n", (size_t)sizeof(af_t_S65), (unsigned)_Alignof(af_t_S65));
    fprintf(f, "NL S64 %zu %u\n", (size_t)sizeof(af_t_S64), (unsigned)_Alignof(af_t_S64));
    fprintf(f, "NL S70 %zu %u\n", (size_t)sizeof(af_t_S70), (unsigned)_Alignof(af_t_S70));
    fprintf(f, "NO P4/S24/L4 %zu\n", (size_t)offsetof(af_t_S24, f_L4));
    fprintf(f, "NO P4/S24/S14/L5 %zu\n", (size_t)offsetof(af_t_S24, f_S14.f_L5));
    fprintf(f, "NO P4/S24/S14/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S24, f_S14.f_A7[0]));
    fprintf(f, "NO P4/S24/S14/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S24, f_S14.f_A7[1]));
    fprintf(f, "NO P4/S24/S14/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S24, f_S14.f_A7[2]));
    fprintf(f, "NO P4/S24/S14/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S24, f_S14.f_A9[0]));
    fprintf(f, "NO P4/S24/S14/S13/L10 %zu\n", (size_t)offsetof(af_t_S24, f_S14.f_S13.f_L10));
    fprintf(f, "NO P4/S24/S14/S13/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S24, f_S14.f_S13.f_A12[0]));
    fprintf(f, "NO P4/S24/S14/S13/A12[1]/L11 %zu\n", (size_t)offsetof(af_t_S24, f_S14.f_S13.f_A12[1]));
    fprintf(f, "NO P4/S24/L15 %zu\n", (size_t)offsetof(af_t_S24, f_L15));
    fprintf(f, "NO P4/S24/S21/L16 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_L16));
    fprintf(f, "NO P4/S24/S21/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A18[0]));
    fprintf(f, "NO P4/S24/S21/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A18[1]));
    fprintf(f, "NO P4/S24/S21/A18[2]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A18[2]));
    fprintf(f, "NO P4/S24/S21/A18[3]/L17 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A18[3]));
    fprintf(f, "NO P4/S24/S21/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A20[0]));
    fprintf(f, "NO P4/S24/S21/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S24, f_S21.f_A20[1]));
    fprintf(f, "NO P4/S24/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S24, f_A23[0]));
    fprintf(f, "NO P6/S42/S38/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A27[0]));
    fprintf(f, "NO P6/S42/S38/A27[1]/L26 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A27[1]));
    fprintf(f, "NO P6/S42/S38/A27[2]/L26 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A27[2]));
    fprintf(f, "NO P6/S42/S38/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A29[0]));
    fprintf(f, "NO P6/S42/S38/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A29[1]));
    fprintf(f, "NO P6/S42/S38/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A29[2]));
    fprintf(f, "NO P6/S42/S38/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A29[3]));
    fprintf(f, "NO P6/S42/S38/S34/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_S34.f_A31[0]));
    fprintf(f, "NO P6/S42/S38/S34/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_S34.f_A31[1]));
    fprintf(f, "NO P6/S42/S38/S34/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_S34.f_A31[2]));
    fprintf(f, "NO P6/S42/S38/S34/A31[3]/L30 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_S34.f_A31[3]));
    fprintf(f, "NO P6/S42/S38/S34/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_S34.f_A33[0]));
    fprintf(f, "NO P6/S42/S38/S34/A33[1]/L32 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_S34.f_A33[1]));
    fprintf(f, "NO P6/S42/S38/S34/A33[2]/L32 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_S34.f_A33[2]));
    fprintf(f, "NO P6/S42/S38/S34/A33[3]/L32 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_S34.f_A33[3]));
    fprintf(f, "NO P6/S42/S38/L35 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_L35));
    fprintf(f, "NO P6/S42/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A37[0]));
    fprintf(f, "NO P6/S42/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A37[1]));
    fprintf(f, "NO P6/S42/S38/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A37[2]));
    fprintf(f, "NO P6/S42/S38/A37[3]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A37[3]));
    fprintf(f, "NO P6/S42/S40/L39 %zu\n", (size_t)offsetof(af_t_S42, f_S40.f_L39));
    fprintf(f, "NO P6/S42/L41 %zu\n", (size_t)offsetof(af_t_S42, f_L41));
    fprintf(f, "NO P7/S66/L43 %zu\n", (size_t)offsetof(af_t_S66, f_L43));
    fprintf(f, "NO P7/S66/L44 %zu\n", (size_t)offsetof(af_t_S66, f_L44));
    fprintf(f, "NO P7/S66/S53/S51/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_S51.f_A46[0]));
    fprintf(f, "NO P7/S66/S53/S51/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_S51.f_A46[1]));
    fprintf(f, "NO P7/S66/S53/S51/A46[2]/L45 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_S51.f_A46[2]));
    fprintf(f, "NO P7/S66/S53/S51/A46[3]/L45 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_S51.f_A46[3]));
    fprintf(f, "NO P7/S66/S53/S51/L47 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_S51.f_L47));
    fprintf(f, "NO P7/S66/S53/S51/L48 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_S51.f_L48));
    fprintf(f, "NO P7/S66/S53/S51/A50[0]/L49 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_S51.f_A50[0]));
    fprintf(f, "NO P7/S66/S53/S51/A50[1]/L49 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_S51.f_A50[1]));
    fprintf(f, "NO P7/S66/S53/L52 %zu\n", (size_t)offsetof(af_t_S66, f_S53.f_L52));
    fprintf(f, "NO P7/S66/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S66, f_A55[0]));
    fprintf(f, "NO P7/S66/A55[1]/L54 %zu\n", (size_t)offsetof(af_t_S66, f_A55[1]));
    fprintf(f, "NO P7/S66/A55[2]/L54 %zu\n", (size_t)offsetof(af_t_S66, f_A55[2]));
    fprintf(f, "NO P7/S66/A55[3]/L54 %zu\n", (size_t)offsetof(af_t_S66, f_A55[3]));
    fprintf(f, "NO P7/S66/S65/L56 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_L56));
    fprintf(f, "NO P7/S66/S65/S64/A58[0]/L57 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_S64.f_A58[0]));
    fprintf(f, "NO P7/S66/S65/S64/A58[1]/L57 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_S64.f_A58[1]));
    fprintf(f, "NO P7/S66/S65/S64/A60[0]/L59 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_S64.f_A60[0]));
    fprintf(f, "NO P7/S66/S65/S64/A60[1]/L59 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_S64.f_A60[1]));
    fprintf(f, "NO P7/S66/S65/S64/A60[2]/L59 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_S64.f_A60[2]));
    fprintf(f, "NO P7/S66/S65/S64/L61 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_S64.f_L61));
    fprintf(f, "NO P7/S66/S65/S64/A63[0]/L62 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_S64.f_A63[0]));
    fprintf(f, "NO P7/S66/S65/S64/A63[1]/L62 %zu\n", (size_t)offsetof(af_t_S66, f_S65.f_S64.f_A63[1]));
    fprintf(f, "NO P9/S70/L68 %zu\n", (size_t)offsetof(af_t_S70, f_L68));
    fprintf(f, "NO P9/S70/L69 %zu\n", (size_t)offsetof(af_t_S70, f_L69));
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

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9) {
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
    af_R_t af_r;
    af_r = (double)((p_P1) + (2));
    return af_r;
}
