/* AUTO-GENERATED native unit for case r2026-017. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S9 %zu %u\n", (size_t)sizeof(af_t_S9), (unsigned)_Alignof(af_t_S9));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S20 %zu %u\n", (size_t)sizeof(af_t_S20), (unsigned)_Alignof(af_t_S20));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S32 %zu %u\n", (size_t)sizeof(af_t_S32), (unsigned)_Alignof(af_t_S32));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S50 %zu %u\n", (size_t)sizeof(af_t_S50), (unsigned)_Alignof(af_t_S50));
    fprintf(f, "NL S57 %zu %u\n", (size_t)sizeof(af_t_S57), (unsigned)_Alignof(af_t_S57));
    fprintf(f, "NL S60 %zu %u\n", (size_t)sizeof(af_t_S60), (unsigned)_Alignof(af_t_S60));
    fprintf(f, "NL S69 %zu %u\n", (size_t)sizeof(af_t_S69), (unsigned)_Alignof(af_t_S69));
    fprintf(f, "NL S65 %zu %u\n", (size_t)sizeof(af_t_S65), (unsigned)_Alignof(af_t_S65));
    fprintf(f, "NO P0/S11/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S11, f_A1[0]));
    fprintf(f, "NO P0/S11/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S11, f_A1[1]));
    fprintf(f, "NO P0/S11/A1[2]/L0 %zu\n", (size_t)offsetof(af_t_S11, f_A1[2]));
    fprintf(f, "NO P0/S11/S4/L2 %zu\n", (size_t)offsetof(af_t_S11, f_S4.f_L2));
    fprintf(f, "NO P0/S11/S4/L3 %zu\n", (size_t)offsetof(af_t_S11, f_S4.f_L3));
    fprintf(f, "NO P0/S11/L5 %zu\n", (size_t)offsetof(af_t_S11, f_L5));
    fprintf(f, "NO P0/S11/A10[0]/S9/L6 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_L6));
    fprintf(f, "NO P0/S11/A10[0]/S9/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A8[0]));
    fprintf(f, "NO P0/S11/A10[0]/S9/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[0].f_A8[1]));
    fprintf(f, "NO P0/S11/A10[1]/S9/L6 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_L6));
    fprintf(f, "NO P0/S11/A10[1]/S9/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A8[0]));
    fprintf(f, "NO P0/S11/A10[1]/S9/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[1].f_A8[1]));
    fprintf(f, "NO P0/S11/A10[2]/S9/L6 %zu\n", (size_t)offsetof(af_t_S11, f_A10[2].f_L6));
    fprintf(f, "NO P0/S11/A10[2]/S9/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[2].f_A8[0]));
    fprintf(f, "NO P0/S11/A10[2]/S9/A8[1]/L7 %zu\n", (size_t)offsetof(af_t_S11, f_A10[2].f_A8[1]));
    fprintf(f, "NO P1/S22/L12 %zu\n", (size_t)offsetof(af_t_S22, f_L12));
    fprintf(f, "NO P1/S22/L13 %zu\n", (size_t)offsetof(af_t_S22, f_L13));
    fprintf(f, "NO P1/S22/S21/L14 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_L14));
    fprintf(f, "NO P1/S22/S21/S20/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_S20.f_A16[0]));
    fprintf(f, "NO P1/S22/S21/S20/L17 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_S20.f_L17));
    fprintf(f, "NO P1/S22/S21/S20/A19[0]/L18 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_S20.f_A19[0]));
    fprintf(f, "NO P1/S22/S21/S20/A19[1]/L18 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_S20.f_A19[1]));
    fprintf(f, "NO P1/S22/S21/S20/A19[2]/L18 %zu\n", (size_t)offsetof(af_t_S22, f_S21.f_S20.f_A19[2]));
    fprintf(f, "NO P2/S36/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S36, f_A24[0]));
    fprintf(f, "NO P2/S36/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S36, f_A24[1]));
    fprintf(f, "NO P2/S36/A33[0]/S32/L25 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_L25));
    fprintf(f, "NO P2/S36/A33[0]/S32/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_A27[0]));
    fprintf(f, "NO P2/S36/A33[0]/S32/A27[1]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_A27[1]));
    fprintf(f, "NO P2/S36/A33[0]/S32/A27[2]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_A27[2]));
    fprintf(f, "NO P2/S36/A33[0]/S32/A27[3]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_A27[3]));
    fprintf(f, "NO P2/S36/A33[0]/S32/L28 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_L28));
    fprintf(f, "NO P2/S36/A33[0]/S32/L29 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_L29));
    fprintf(f, "NO P2/S36/A33[0]/S32/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_A31[0]));
    fprintf(f, "NO P2/S36/A33[0]/S32/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_A31[1]));
    fprintf(f, "NO P2/S36/A33[0]/S32/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S36, f_A33[0].f_A31[2]));
    fprintf(f, "NO P2/S36/A33[1]/S32/L25 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_L25));
    fprintf(f, "NO P2/S36/A33[1]/S32/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_A27[0]));
    fprintf(f, "NO P2/S36/A33[1]/S32/A27[1]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_A27[1]));
    fprintf(f, "NO P2/S36/A33[1]/S32/A27[2]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_A27[2]));
    fprintf(f, "NO P2/S36/A33[1]/S32/A27[3]/L26 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_A27[3]));
    fprintf(f, "NO P2/S36/A33[1]/S32/L28 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_L28));
    fprintf(f, "NO P2/S36/A33[1]/S32/L29 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_L29));
    fprintf(f, "NO P2/S36/A33[1]/S32/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_A31[0]));
    fprintf(f, "NO P2/S36/A33[1]/S32/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_A31[1]));
    fprintf(f, "NO P2/S36/A33[1]/S32/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S36, f_A33[1].f_A31[2]));
    fprintf(f, "NO P2/S36/L34 %zu\n", (size_t)offsetof(af_t_S36, f_L34));
    fprintf(f, "NO P2/S36/L35 %zu\n", (size_t)offsetof(af_t_S36, f_L35));
    fprintf(f, "NO P3/S42/L37 %zu\n", (size_t)offsetof(af_t_S42, f_L37));
    fprintf(f, "NO P3/S42/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A39[0]));
    fprintf(f, "NO P3/S42/A39[1]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A39[1]));
    fprintf(f, "NO P3/S42/A39[2]/L38 %zu\n", (size_t)offsetof(af_t_S42, f_A39[2]));
    fprintf(f, "NO P3/S42/L40 %zu\n", (size_t)offsetof(af_t_S42, f_L40));
    fprintf(f, "NO P3/S42/L41 %zu\n", (size_t)offsetof(af_t_S42, f_L41));
    fprintf(f, "NO P4/S53/L43 %zu\n", (size_t)offsetof(af_t_S53, f_L43));
    fprintf(f, "NO P4/S53/L44 %zu\n", (size_t)offsetof(af_t_S53, f_L44));
    fprintf(f, "NO P4/S53/A51[0]/S50/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_A46[0]));
    fprintf(f, "NO P4/S53/A51[0]/S50/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_A46[1]));
    fprintf(f, "NO P4/S53/A51[0]/S50/A46[2]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_A46[2]));
    fprintf(f, "NO P4/S53/A51[0]/S50/A46[3]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_A46[3]));
    fprintf(f, "NO P4/S53/A51[0]/S50/L47 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_L47));
    fprintf(f, "NO P4/S53/A51[0]/S50/A49[0]/L48 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_A49[0]));
    fprintf(f, "NO P4/S53/A51[0]/S50/A49[1]/L48 %zu\n", (size_t)offsetof(af_t_S53, f_A51[0].f_A49[1]));
    fprintf(f, "NO P4/S53/L52 %zu\n", (size_t)offsetof(af_t_S53, f_L52));
    fprintf(f, "NO P5/S57/L54 %zu\n", (size_t)offsetof(af_t_S57, f_L54));
    fprintf(f, "NO P5/S57/A56[0]/L55 %zu\n", (size_t)offsetof(af_t_S57, f_A56[0]));
    fprintf(f, "NO P5/S57/A56[1]/L55 %zu\n", (size_t)offsetof(af_t_S57, f_A56[1]));
    fprintf(f, "NO P5/S57/A56[2]/L55 %zu\n", (size_t)offsetof(af_t_S57, f_A56[2]));
    fprintf(f, "NO P7/S60/L59 %zu\n", (size_t)offsetof(af_t_S60, f_L59));
    fprintf(f, "NO RET/S69/L61 %zu\n", (size_t)offsetof(af_t_S69, f_L61));
    fprintf(f, "NO RET/S69/L62 %zu\n", (size_t)offsetof(af_t_S69, f_L62));
    fprintf(f, "NO RET/S69/S65/L63 %zu\n", (size_t)offsetof(af_t_S69, f_S65.f_L63));
    fprintf(f, "NO RET/S69/S65/L64 %zu\n", (size_t)offsetof(af_t_S69, f_S65.f_L64));
    fprintf(f, "NO RET/S69/A67[0]/L66 %zu\n", (size_t)offsetof(af_t_S69, f_A67[0]));
    fprintf(f, "NO RET/S69/A67[1]/L66 %zu\n", (size_t)offsetof(af_t_S69, f_A67[1]));
    fprintf(f, "NO RET/S69/A67[2]/L66 %zu\n", (size_t)offsetof(af_t_S69, f_A67[2]));
    fprintf(f, "NO RET/S69/L68 %zu\n", (size_t)offsetof(af_t_S69, f_L68));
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
    af_r.f_L61 = (int8_t)(p_P2.f_L34);
    af_r.f_L62 = (float)((p_P4.f_A51[0].f_A49[0]) + (p_P2.f_L34));
    af_r.f_S65.f_L63 = (int32_t)((p_P1.f_S21.f_S20.f_A19[1]) + (p_P0.f_A10[1].f_A8[0]));
    af_r.f_S65.f_L64 = (uint16_t)((p_P4.f_A51[0].f_A46[3]) + (p_P3.f_A39[2]));
    af_r.f_A67[0] = (uint16_t)((p_P3.f_L41) + (p_P0.f_A1[1]));
    af_r.f_A67[1] = (uint16_t)((p_P3.f_L41) + (2));
    af_r.f_A67[2] = (uint16_t)((p_P4.f_A51[0].f_A49[0]) + (3));
    af_r.f_L68 = (int8_t)(p_P0.f_A10[0].f_L6);
    return af_r;
}
