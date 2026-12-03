/* AUTO-GENERATED native unit for case r3016-017. */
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
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S37 %zu %u\n", (size_t)sizeof(af_t_S37), (unsigned)_Alignof(af_t_S37));
    fprintf(f, "NL S35 %zu %u\n", (size_t)sizeof(af_t_S35), (unsigned)_Alignof(af_t_S35));
    fprintf(f, "NL S34 %zu %u\n", (size_t)sizeof(af_t_S34), (unsigned)_Alignof(af_t_S34));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S52 %zu %u\n", (size_t)sizeof(af_t_S52), (unsigned)_Alignof(af_t_S52));
    fprintf(f, "NL S51 %zu %u\n", (size_t)sizeof(af_t_S51), (unsigned)_Alignof(af_t_S51));
    fprintf(f, "NL S70 %zu %u\n", (size_t)sizeof(af_t_S70), (unsigned)_Alignof(af_t_S70));
    fprintf(f, "NL S69 %zu %u\n", (size_t)sizeof(af_t_S69), (unsigned)_Alignof(af_t_S69));
    fprintf(f, "NL S67 %zu %u\n", (size_t)sizeof(af_t_S67), (unsigned)_Alignof(af_t_S67));
    fprintf(f, "NL S78 %zu %u\n", (size_t)sizeof(af_t_S78), (unsigned)_Alignof(af_t_S78));
    fprintf(f, "NO P0/S3/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S3, f_A1[0]));
    fprintf(f, "NO P0/S3/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S3, f_A1[1]));
    fprintf(f, "NO P0/S3/L2 %zu\n", (size_t)offsetof(af_t_S3, f_L2));
    fprintf(f, "NO P1/S11/L4 %zu\n", (size_t)offsetof(af_t_S11, f_L4));
    fprintf(f, "NO P1/S11/A8[0]/S7/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[0].f_A6[0]));
    fprintf(f, "NO P1/S11/A8[0]/S7/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[0].f_A6[1]));
    fprintf(f, "NO P1/S11/A8[0]/S7/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[0].f_A6[2]));
    fprintf(f, "NO P1/S11/A8[1]/S7/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[1].f_A6[0]));
    fprintf(f, "NO P1/S11/A8[1]/S7/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[1].f_A6[1]));
    fprintf(f, "NO P1/S11/A8[1]/S7/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[1].f_A6[2]));
    fprintf(f, "NO P1/S11/A8[2]/S7/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[2].f_A6[0]));
    fprintf(f, "NO P1/S11/A8[2]/S7/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[2].f_A6[1]));
    fprintf(f, "NO P1/S11/A8[2]/S7/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[2].f_A6[2]));
    fprintf(f, "NO P1/S11/A8[3]/S7/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[3].f_A6[0]));
    fprintf(f, "NO P1/S11/A8[3]/S7/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[3].f_A6[1]));
    fprintf(f, "NO P1/S11/A8[3]/S7/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S11, f_A8[3].f_A6[2]));
    fprintf(f, "NO P1/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0]));
    fprintf(f, "NO P1/S11/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1]));
    fprintf(f, "NO P1/S11/A10[2]/L9 %zu\n", (size_t)offsetof(af_t_S11, f_A10[2]));
    fprintf(f, "NO P2/S17/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S17, f_A13[0]));
    fprintf(f, "NO P2/S17/L14 %zu\n", (size_t)offsetof(af_t_S17, f_L14));
    fprintf(f, "NO P2/S17/S16/L15 %zu\n", (size_t)offsetof(af_t_S17, f_S16.f_L15));
    fprintf(f, "NO P3/S23/L18 %zu\n", (size_t)offsetof(af_t_S23, f_L18));
    fprintf(f, "NO P3/S23/L19 %zu\n", (size_t)offsetof(af_t_S23, f_L19));
    fprintf(f, "NO P3/S23/L20 %zu\n", (size_t)offsetof(af_t_S23, f_L20));
    fprintf(f, "NO P3/S23/S22/L21 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_L21));
    fprintf(f, "NO P5/S37/L25 %zu\n", (size_t)offsetof(af_t_S37, f_L25));
    fprintf(f, "NO P5/S37/S35/L26 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_L26));
    fprintf(f, "NO P5/S37/S35/L27 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_L27));
    fprintf(f, "NO P5/S37/S35/S34/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_S34.f_A29[0]));
    fprintf(f, "NO P5/S37/S35/S34/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_S34.f_A29[1]));
    fprintf(f, "NO P5/S37/S35/S34/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_S34.f_A29[2]));
    fprintf(f, "NO P5/S37/S35/S34/L30 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_S34.f_L30));
    fprintf(f, "NO P5/S37/S35/S34/L31 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_S34.f_L31));
    fprintf(f, "NO P5/S37/S35/S34/L32 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_S34.f_L32));
    fprintf(f, "NO P5/S37/S35/S34/L33 %zu\n", (size_t)offsetof(af_t_S37, f_S35.f_S34.f_L33));
    fprintf(f, "NO P5/S37/L36 %zu\n", (size_t)offsetof(af_t_S37, f_L36));
    fprintf(f, "NO P6/S39/L38 %zu\n", (size_t)offsetof(af_t_S39, f_L38));
    fprintf(f, "NO P7/S53/L40 %zu\n", (size_t)offsetof(af_t_S53, f_L40));
    fprintf(f, "NO P7/S53/S42/L41 %zu\n", (size_t)offsetof(af_t_S53, f_S42.f_L41));
    fprintf(f, "NO P7/S53/L43 %zu\n", (size_t)offsetof(af_t_S53, f_L43));
    fprintf(f, "NO P7/S53/S52/L44 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_L44));
    fprintf(f, "NO P7/S53/S52/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_L45));
    fprintf(f, "NO P7/S53/S52/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_A47[0]));
    fprintf(f, "NO P7/S53/S52/A47[1]/L46 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_A47[1]));
    fprintf(f, "NO P7/S53/S52/S51/L48 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_L48));
    fprintf(f, "NO P7/S53/S52/S51/L49 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_L49));
    fprintf(f, "NO P7/S53/S52/S51/L50 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_L50));
    fprintf(f, "NO P8/S70/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S70, f_A55[0]));
    fprintf(f, "NO P8/S70/A55[1]/L54 %zu\n", (size_t)offsetof(af_t_S70, f_A55[1]));
    fprintf(f, "NO P8/S70/A55[2]/L54 %zu\n", (size_t)offsetof(af_t_S70, f_A55[2]));
    fprintf(f, "NO P8/S70/A57[0]/L56 %zu\n", (size_t)offsetof(af_t_S70, f_A57[0]));
    fprintf(f, "NO P8/S70/A57[1]/L56 %zu\n", (size_t)offsetof(af_t_S70, f_A57[1]));
    fprintf(f, "NO P8/S70/L58 %zu\n", (size_t)offsetof(af_t_S70, f_L58));
    fprintf(f, "NO P8/S70/L59 %zu\n", (size_t)offsetof(af_t_S70, f_L59));
    fprintf(f, "NO P8/S70/S69/L60 %zu\n", (size_t)offsetof(af_t_S70, f_S69.f_L60));
    fprintf(f, "NO P8/S70/S69/L61 %zu\n", (size_t)offsetof(af_t_S70, f_S69.f_L61));
    fprintf(f, "NO P8/S70/S69/L62 %zu\n", (size_t)offsetof(af_t_S70, f_S69.f_L62));
    fprintf(f, "NO P8/S70/S69/S67/L63 %zu\n", (size_t)offsetof(af_t_S70, f_S69.f_S67.f_L63));
    fprintf(f, "NO P8/S70/S69/S67/A65[0]/L64 %zu\n", (size_t)offsetof(af_t_S70, f_S69.f_S67.f_A65[0]));
    fprintf(f, "NO P8/S70/S69/S67/A65[1]/L64 %zu\n", (size_t)offsetof(af_t_S70, f_S69.f_S67.f_A65[1]));
    fprintf(f, "NO P8/S70/S69/S67/L66 %zu\n", (size_t)offsetof(af_t_S70, f_S69.f_S67.f_L66));
    fprintf(f, "NO P8/S70/S69/L68 %zu\n", (size_t)offsetof(af_t_S70, f_S69.f_L68));
    fprintf(f, "NO RET/S78/A73[0]/L72 %zu\n", (size_t)offsetof(af_t_S78, f_A73[0]));
    fprintf(f, "NO RET/S78/A73[1]/L72 %zu\n", (size_t)offsetof(af_t_S78, f_A73[1]));
    fprintf(f, "NO RET/S78/A73[2]/L72 %zu\n", (size_t)offsetof(af_t_S78, f_A73[2]));
    fprintf(f, "NO RET/S78/A75[0]/L74 %zu\n", (size_t)offsetof(af_t_S78, f_A75[0]));
    fprintf(f, "NO RET/S78/A75[1]/L74 %zu\n", (size_t)offsetof(af_t_S78, f_A75[1]));
    fprintf(f, "NO RET/S78/L76 %zu\n", (size_t)offsetof(af_t_S78, f_L76));
    fprintf(f, "NO RET/S78/L77 %zu\n", (size_t)offsetof(af_t_S78, f_L77));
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
    af_r.f_A73[0] = (int8_t)(p_P3.f_L18);
    af_r.f_A73[1] = (int8_t)((p_P5.f_L25) + (2));
    af_r.f_A73[2] = (int8_t)((p_P7.f_S52.f_L44) + (p_P7.f_S52.f_A47[1]));
    af_r.f_A75[0] = (float)(p_P9);
    af_r.f_A75[1] = (float)((p_P8.f_S69.f_L61) + (1));
    af_r.f_L76 = (int8_t)((p_P7.f_S52.f_S51.f_L48) + (2));
    af_r.f_L77 = (int8_t)((p_P1.f_A8[3].f_A6[1]) + (p_P8.f_A55[1]));
    return af_r;
}
