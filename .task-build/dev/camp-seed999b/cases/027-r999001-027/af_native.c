/* AUTO-GENERATED native unit for case r999001-027. */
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
    fprintf(f, "NL S3 %zu %u\n", (size_t)sizeof(af_t_S3), (unsigned)_Alignof(af_t_S3));
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S27 %zu %u\n", (size_t)sizeof(af_t_S27), (unsigned)_Alignof(af_t_S27));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S26 %zu %u\n", (size_t)sizeof(af_t_S26), (unsigned)_Alignof(af_t_S26));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S45 %zu %u\n", (size_t)sizeof(af_t_S45), (unsigned)_Alignof(af_t_S45));
    fprintf(f, "NL S60 %zu %u\n", (size_t)sizeof(af_t_S60), (unsigned)_Alignof(af_t_S60));
    fprintf(f, "NL S58 %zu %u\n", (size_t)sizeof(af_t_S58), (unsigned)_Alignof(af_t_S58));
    fprintf(f, "NL S55 %zu %u\n", (size_t)sizeof(af_t_S55), (unsigned)_Alignof(af_t_S55));
    fprintf(f, "NL S68 %zu %u\n", (size_t)sizeof(af_t_S68), (unsigned)_Alignof(af_t_S68));
    fprintf(f, "NL S76 %zu %u\n", (size_t)sizeof(af_t_S76), (unsigned)_Alignof(af_t_S76));
    fprintf(f, "NO P0/S4/S3/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S4, f_S3.f_A1[0]));
    fprintf(f, "NO P0/S4/S3/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S4, f_S3.f_A1[1]));
    fprintf(f, "NO P0/S4/S3/A1[2]/L0 %zu\n", (size_t)offsetof(af_t_S4, f_S3.f_A1[2]));
    fprintf(f, "NO P0/S4/S3/A1[3]/L0 %zu\n", (size_t)offsetof(af_t_S4, f_S3.f_A1[3]));
    fprintf(f, "NO P0/S4/S3/L2 %zu\n", (size_t)offsetof(af_t_S4, f_S3.f_L2));
    fprintf(f, "NO P2/S7/L6 %zu\n", (size_t)offsetof(af_t_S7, f_L6));
    fprintf(f, "NO P3/S11/L8 %zu\n", (size_t)offsetof(af_t_S11, f_L8));
    fprintf(f, "NO P3/S11/L9 %zu\n", (size_t)offsetof(af_t_S11, f_L9));
    fprintf(f, "NO P3/S11/L10 %zu\n", (size_t)offsetof(af_t_S11, f_L10));
    fprintf(f, "NO P4/S14/L12 %zu\n", (size_t)offsetof(af_t_S14, f_L12));
    fprintf(f, "NO P4/S14/L13 %zu\n", (size_t)offsetof(af_t_S14, f_L13));
    fprintf(f, "NO P5/S39/S27/S21/L15 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_S21.f_L15));
    fprintf(f, "NO P5/S39/S27/S21/A17[0]/L16 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_S21.f_A17[0]));
    fprintf(f, "NO P5/S39/S27/S21/A17[1]/L16 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_S21.f_A17[1]));
    fprintf(f, "NO P5/S39/S27/S21/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_S21.f_A19[0]));
    fprintf(f, "NO P5/S39/S27/S21/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_S21.f_A19[1]));
    fprintf(f, "NO P5/S39/S27/S21/L20 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_S21.f_L20));
    fprintf(f, "NO P5/S39/S27/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_A23[0]));
    fprintf(f, "NO P5/S39/S27/A23[1]/L22 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_A23[1]));
    fprintf(f, "NO P5/S39/S27/S26/L24 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_S26.f_L24));
    fprintf(f, "NO P5/S39/S27/S26/L25 %zu\n", (size_t)offsetof(af_t_S39, f_S27.f_S26.f_L25));
    fprintf(f, "NO P5/S39/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S39, f_A29[0]));
    fprintf(f, "NO P5/S39/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S39, f_A29[1]));
    fprintf(f, "NO P5/S39/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S39, f_A29[2]));
    fprintf(f, "NO P5/S39/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S39, f_A29[3]));
    fprintf(f, "NO P5/S39/S38/L30 %zu\n", (size_t)offsetof(af_t_S39, f_S38.f_L30));
    fprintf(f, "NO P5/S39/S38/L31 %zu\n", (size_t)offsetof(af_t_S39, f_S38.f_L31));
    fprintf(f, "NO P5/S39/S38/S36/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S39, f_S38.f_S36.f_A33[0]));
    fprintf(f, "NO P5/S39/S38/S36/A33[1]/L32 %zu\n", (size_t)offsetof(af_t_S39, f_S38.f_S36.f_A33[1]));
    fprintf(f, "NO P5/S39/S38/S36/L34 %zu\n", (size_t)offsetof(af_t_S39, f_S38.f_S36.f_L34));
    fprintf(f, "NO P5/S39/S38/S36/L35 %zu\n", (size_t)offsetof(af_t_S39, f_S38.f_S36.f_L35));
    fprintf(f, "NO P5/S39/S38/L37 %zu\n", (size_t)offsetof(af_t_S39, f_S38.f_L37));
    fprintf(f, "NO P6/S45/L40 %zu\n", (size_t)offsetof(af_t_S45, f_L40));
    fprintf(f, "NO P6/S45/L41 %zu\n", (size_t)offsetof(af_t_S45, f_L41));
    fprintf(f, "NO P6/S45/L42 %zu\n", (size_t)offsetof(af_t_S45, f_L42));
    fprintf(f, "NO P6/S45/A44[0]/L43 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0]));
    fprintf(f, "NO P6/S45/A44[1]/L43 %zu\n", (size_t)offsetof(af_t_S45, f_A44[1]));
    fprintf(f, "NO P6/S45/A44[2]/L43 %zu\n", (size_t)offsetof(af_t_S45, f_A44[2]));
    fprintf(f, "NO P7/S60/S58/L46 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_L46));
    fprintf(f, "NO P7/S60/S58/A48[0]/L47 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_A48[0]));
    fprintf(f, "NO P7/S60/S58/A48[1]/L47 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_A48[1]));
    fprintf(f, "NO P7/S60/S58/A48[2]/L47 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_A48[2]));
    fprintf(f, "NO P7/S60/S58/L49 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_L49));
    fprintf(f, "NO P7/S60/S58/S55/A51[0]/L50 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_S55.f_A51[0]));
    fprintf(f, "NO P7/S60/S58/S55/A51[1]/L50 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_S55.f_A51[1]));
    fprintf(f, "NO P7/S60/S58/S55/A51[2]/L50 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_S55.f_A51[2]));
    fprintf(f, "NO P7/S60/S58/S55/A51[3]/L50 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_S55.f_A51[3]));
    fprintf(f, "NO P7/S60/S58/S55/L52 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_S55.f_L52));
    fprintf(f, "NO P7/S60/S58/S55/A54[0]/L53 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_S55.f_A54[0]));
    fprintf(f, "NO P7/S60/S58/S55/A54[1]/L53 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_S55.f_A54[1]));
    fprintf(f, "NO P7/S60/S58/A57[0]/L56 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_A57[0]));
    fprintf(f, "NO P7/S60/S58/A57[1]/L56 %zu\n", (size_t)offsetof(af_t_S60, f_S58.f_A57[1]));
    fprintf(f, "NO P7/S60/L59 %zu\n", (size_t)offsetof(af_t_S60, f_L59));
    fprintf(f, "NO P9/S68/A63[0]/L62 %zu\n", (size_t)offsetof(af_t_S68, f_A63[0]));
    fprintf(f, "NO P9/S68/L64 %zu\n", (size_t)offsetof(af_t_S68, f_L64));
    fprintf(f, "NO P9/S68/L65 %zu\n", (size_t)offsetof(af_t_S68, f_L65));
    fprintf(f, "NO P9/S68/L66 %zu\n", (size_t)offsetof(af_t_S68, f_L66));
    fprintf(f, "NO P9/S68/L67 %zu\n", (size_t)offsetof(af_t_S68, f_L67));
    fprintf(f, "NO RET/S76/A70[0]/L69 %zu\n", (size_t)offsetof(af_t_S76, f_A70[0]));
    fprintf(f, "NO RET/S76/A70[1]/L69 %zu\n", (size_t)offsetof(af_t_S76, f_A70[1]));
    fprintf(f, "NO RET/S76/L71 %zu\n", (size_t)offsetof(af_t_S76, f_L71));
    fprintf(f, "NO RET/S76/L72 %zu\n", (size_t)offsetof(af_t_S76, f_L72));
    fprintf(f, "NO RET/S76/A74[0]/L73 %zu\n", (size_t)offsetof(af_t_S76, f_A74[0]));
    fprintf(f, "NO RET/S76/A74[1]/L73 %zu\n", (size_t)offsetof(af_t_S76, f_A74[1]));
    fprintf(f, "NO RET/S76/A74[2]/L73 %zu\n", (size_t)offsetof(af_t_S76, f_A74[2]));
    fprintf(f, "NO RET/S76/L75 %zu\n", (size_t)offsetof(af_t_S76, f_L75));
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
    af_r.f_A70[0] = (uint16_t)((p_P5.f_S27.f_A23[0]) + (p_P5.f_S38.f_S36.f_A33[1]));
    af_r.f_A70[1] = (uint16_t)(p_P6.f_L42);
    af_r.f_L71 = (int32_t)((p_P7.f_S58.f_S55.f_A51[1]) + (1));
    af_r.f_L72 = (uint16_t)(p_P5.f_S38.f_S36.f_A33[1]);
    af_r.f_A74[0] = (int32_t)((p_P9.f_L67) + (p_P5.f_S27.f_S21.f_A17[1]));
    af_r.f_A74[1] = (int32_t)(p_P5.f_S27.f_A23[0]);
    af_r.f_A74[2] = (int32_t)(p_P5.f_S27.f_S21.f_L15);
    af_r.f_L75 = (float)((p_P8) + (2));
    return af_r;
}
