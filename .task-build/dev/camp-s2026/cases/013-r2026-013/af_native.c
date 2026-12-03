/* AUTO-GENERATED native unit for case r2026-013. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S3 %zu %u\n", (size_t)sizeof(af_t_S3), (unsigned)_Alignof(af_t_S3));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S58 %zu %u\n", (size_t)sizeof(af_t_S58), (unsigned)_Alignof(af_t_S58));
    fprintf(f, "NL S56 %zu %u\n", (size_t)sizeof(af_t_S56), (unsigned)_Alignof(af_t_S56));
    fprintf(f, "NL S65 %zu %u\n", (size_t)sizeof(af_t_S65), (unsigned)_Alignof(af_t_S65));
    fprintf(f, "NL S64 %zu %u\n", (size_t)sizeof(af_t_S64), (unsigned)_Alignof(af_t_S64));
    fprintf(f, "NO P0/S21/A4[0]/S3/L0 %zu\n", (size_t)offsetof(af_t_S21, f_A4[0].f_L0));
    fprintf(f, "NO P0/S21/A4[0]/S3/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S21, f_A4[0].f_A2[0]));
    fprintf(f, "NO P0/S21/A4[0]/S3/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S21, f_A4[0].f_A2[1]));
    fprintf(f, "NO P0/S21/A4[0]/S3/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S21, f_A4[0].f_A2[2]));
    fprintf(f, "NO P0/S21/A4[0]/S3/A2[3]/L1 %zu\n", (size_t)offsetof(af_t_S21, f_A4[0].f_A2[3]));
    fprintf(f, "NO P0/S21/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S21, f_A6[0]));
    fprintf(f, "NO P0/S21/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S21, f_A6[1]));
    fprintf(f, "NO P0/S21/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S21, f_A6[2]));
    fprintf(f, "NO P0/S21/A6[3]/L5 %zu\n", (size_t)offsetof(af_t_S21, f_A6[3]));
    fprintf(f, "NO P0/S21/L7 %zu\n", (size_t)offsetof(af_t_S21, f_L7));
    fprintf(f, "NO P0/S21/L8 %zu\n", (size_t)offsetof(af_t_S21, f_L8));
    fprintf(f, "NO P0/S21/S20/S14/L9 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_S14.f_L9));
    fprintf(f, "NO P0/S21/S20/S14/L10 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_S14.f_L10));
    fprintf(f, "NO P0/S21/S20/S14/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_S14.f_A12[0]));
    fprintf(f, "NO P0/S21/S20/S14/A12[1]/L11 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_S14.f_A12[1]));
    fprintf(f, "NO P0/S21/S20/S14/A12[2]/L11 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_S14.f_A12[2]));
    fprintf(f, "NO P0/S21/S20/S14/L13 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_S14.f_L13));
    fprintf(f, "NO P0/S21/S20/L15 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_L15));
    fprintf(f, "NO P0/S21/S20/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_A17[0]));
    fprintf(f, "NO P0/S21/S20/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_A17[1]));
    fprintf(f, "NO P0/S21/S20/A17[2]/L16 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_A17[2]));
    fprintf(f, "NO P0/S21/S20/L18 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_L18));
    fprintf(f, "NO P0/S21/S20/L19 %zu\n", (size_t)offsetof(af_t_S21, f_S20.f_L19));
    fprintf(f, "NO P3/S28/L24 %zu\n", (size_t)offsetof(af_t_S28, f_L24));
    fprintf(f, "NO P3/S28/S26/L25 %zu\n", (size_t)offsetof(af_t_S28, f_S26.f_L25));
    fprintf(f, "NO P3/S28/L27 %zu\n", (size_t)offsetof(af_t_S28, f_L27));
    fprintf(f, "NO P4/S42/S35/L29 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_L29));
    fprintf(f, "NO P4/S42/S35/L30 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_L30));
    fprintf(f, "NO P4/S42/S35/S34/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_S34.f_A32[0]));
    fprintf(f, "NO P4/S42/S35/S34/A32[1]/L31 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_S34.f_A32[1]));
    fprintf(f, "NO P4/S42/S35/S34/L33 %zu\n", (size_t)offsetof(af_t_S42, f_S35.f_S34.f_L33));
    fprintf(f, "NO P4/S42/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A37[0]));
    fprintf(f, "NO P4/S42/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A37[1]));
    fprintf(f, "NO P4/S42/S38/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S42, f_S38.f_A37[2]));
    fprintf(f, "NO P4/S42/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S42, f_A40[0]));
    fprintf(f, "NO P4/S42/L41 %zu\n", (size_t)offsetof(af_t_S42, f_L41));
    fprintf(f, "NO P10/S58/L48 %zu\n", (size_t)offsetof(af_t_S58, f_L48));
    fprintf(f, "NO P10/S58/L49 %zu\n", (size_t)offsetof(af_t_S58, f_L49));
    fprintf(f, "NO P10/S58/L50 %zu\n", (size_t)offsetof(af_t_S58, f_L50));
    fprintf(f, "NO P10/S58/L51 %zu\n", (size_t)offsetof(af_t_S58, f_L51));
    fprintf(f, "NO P10/S58/A57[0]/S56/L52 %zu\n", (size_t)offsetof(af_t_S58, f_A57[0].f_L52));
    fprintf(f, "NO P10/S58/A57[0]/S56/A54[0]/L53 %zu\n", (size_t)offsetof(af_t_S58, f_A57[0].f_A54[0]));
    fprintf(f, "NO P10/S58/A57[0]/S56/L55 %zu\n", (size_t)offsetof(af_t_S58, f_A57[0].f_L55));
    fprintf(f, "NO P10/S58/A57[1]/S56/L52 %zu\n", (size_t)offsetof(af_t_S58, f_A57[1].f_L52));
    fprintf(f, "NO P10/S58/A57[1]/S56/A54[0]/L53 %zu\n", (size_t)offsetof(af_t_S58, f_A57[1].f_A54[0]));
    fprintf(f, "NO P10/S58/A57[1]/S56/L55 %zu\n", (size_t)offsetof(af_t_S58, f_A57[1].f_L55));
    fprintf(f, "NO P10/S58/A57[2]/S56/L52 %zu\n", (size_t)offsetof(af_t_S58, f_A57[2].f_L52));
    fprintf(f, "NO P10/S58/A57[2]/S56/A54[0]/L53 %zu\n", (size_t)offsetof(af_t_S58, f_A57[2].f_A54[0]));
    fprintf(f, "NO P10/S58/A57[2]/S56/L55 %zu\n", (size_t)offsetof(af_t_S58, f_A57[2].f_L55));
    fprintf(f, "NO P10/S58/A57[3]/S56/L52 %zu\n", (size_t)offsetof(af_t_S58, f_A57[3].f_L52));
    fprintf(f, "NO P10/S58/A57[3]/S56/A54[0]/L53 %zu\n", (size_t)offsetof(af_t_S58, f_A57[3].f_A54[0]));
    fprintf(f, "NO P10/S58/A57[3]/S56/L55 %zu\n", (size_t)offsetof(af_t_S58, f_A57[3].f_L55));
    fprintf(f, "NO RET/S65/L59 %zu\n", (size_t)offsetof(af_t_S65, f_L59));
    fprintf(f, "NO RET/S65/L60 %zu\n", (size_t)offsetof(af_t_S65, f_L60));
    fprintf(f, "NO RET/S65/L61 %zu\n", (size_t)offsetof(af_t_S65, f_L61));
    fprintf(f, "NO RET/S65/S64/L62 %zu\n", (size_t)offsetof(af_t_S65, f_S64.f_L62));
    fprintf(f, "NO RET/S65/S64/L63 %zu\n", (size_t)offsetof(af_t_S65, f_S64.f_L63));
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
    af_r.f_L59 = (int8_t)(p_P4.f_S35.f_L30);
    af_r.f_L60 = (int32_t)(p_P3.f_S26.f_L25);
    af_r.f_L61 = (int8_t)((p_P10.f_A57[3].f_L52) + (p_P10.f_A57[3].f_A54[0]));
    af_r.f_S64.f_L62 = (uint16_t)((p_P4.f_S35.f_L30) + (p_P0.f_A4[0].f_A2[1]));
    af_r.f_S64.f_L63 = (float)(p_P4.f_S35.f_S34.f_A32[0]);
    return af_r;
}
