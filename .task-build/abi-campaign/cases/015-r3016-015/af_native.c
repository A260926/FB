/* AUTO-GENERATED native unit for case r3016-015. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S7 %zu %u\n", (size_t)sizeof(af_t_S7), (unsigned)_Alignof(af_t_S7));
    fprintf(f, "NL S2 %zu %u\n", (size_t)sizeof(af_t_S2), (unsigned)_Alignof(af_t_S2));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S14 %zu %u\n", (size_t)sizeof(af_t_S14), (unsigned)_Alignof(af_t_S14));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S27 %zu %u\n", (size_t)sizeof(af_t_S27), (unsigned)_Alignof(af_t_S27));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S52 %zu %u\n", (size_t)sizeof(af_t_S52), (unsigned)_Alignof(af_t_S52));
    fprintf(f, "NL S51 %zu %u\n", (size_t)sizeof(af_t_S51), (unsigned)_Alignof(af_t_S51));
    fprintf(f, "NL S67 %zu %u\n", (size_t)sizeof(af_t_S67), (unsigned)_Alignof(af_t_S67));
    fprintf(f, "NL S60 %zu %u\n", (size_t)sizeof(af_t_S60), (unsigned)_Alignof(af_t_S60));
    fprintf(f, "NL S65 %zu %u\n", (size_t)sizeof(af_t_S65), (unsigned)_Alignof(af_t_S65));
    fprintf(f, "NL S69 %zu %u\n", (size_t)sizeof(af_t_S69), (unsigned)_Alignof(af_t_S69));
    fprintf(f, "NO P0/S7/S2/L0 %zu\n", (size_t)offsetof(af_t_S7, f_S2.f_L0));
    fprintf(f, "NO P0/S7/S2/L1 %zu\n", (size_t)offsetof(af_t_S7, f_S2.f_L1));
    fprintf(f, "NO P0/S7/L3 %zu\n", (size_t)offsetof(af_t_S7, f_L3));
    fprintf(f, "NO P0/S7/L4 %zu\n", (size_t)offsetof(af_t_S7, f_L4));
    fprintf(f, "NO P0/S7/L5 %zu\n", (size_t)offsetof(af_t_S7, f_L5));
    fprintf(f, "NO P0/S7/L6 %zu\n", (size_t)offsetof(af_t_S7, f_L6));
    fprintf(f, "NO P3/S19/A15[0]/S14/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[0].f_A11[0]));
    fprintf(f, "NO P3/S19/A15[0]/S14/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[0].f_A11[1]));
    fprintf(f, "NO P3/S19/A15[0]/S14/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[0].f_A11[2]));
    fprintf(f, "NO P3/S19/A15[0]/S14/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S19, f_A15[0].f_A13[0]));
    fprintf(f, "NO P3/S19/A15[0]/S14/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S19, f_A15[0].f_A13[1]));
    fprintf(f, "NO P3/S19/A15[1]/S14/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[1].f_A11[0]));
    fprintf(f, "NO P3/S19/A15[1]/S14/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[1].f_A11[1]));
    fprintf(f, "NO P3/S19/A15[1]/S14/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[1].f_A11[2]));
    fprintf(f, "NO P3/S19/A15[1]/S14/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S19, f_A15[1].f_A13[0]));
    fprintf(f, "NO P3/S19/A15[1]/S14/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S19, f_A15[1].f_A13[1]));
    fprintf(f, "NO P3/S19/A15[2]/S14/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[2].f_A11[0]));
    fprintf(f, "NO P3/S19/A15[2]/S14/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[2].f_A11[1]));
    fprintf(f, "NO P3/S19/A15[2]/S14/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[2].f_A11[2]));
    fprintf(f, "NO P3/S19/A15[2]/S14/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S19, f_A15[2].f_A13[0]));
    fprintf(f, "NO P3/S19/A15[2]/S14/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S19, f_A15[2].f_A13[1]));
    fprintf(f, "NO P3/S19/A15[3]/S14/A11[0]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[3].f_A11[0]));
    fprintf(f, "NO P3/S19/A15[3]/S14/A11[1]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[3].f_A11[1]));
    fprintf(f, "NO P3/S19/A15[3]/S14/A11[2]/L10 %zu\n", (size_t)offsetof(af_t_S19, f_A15[3].f_A11[2]));
    fprintf(f, "NO P3/S19/A15[3]/S14/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S19, f_A15[3].f_A13[0]));
    fprintf(f, "NO P3/S19/A15[3]/S14/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S19, f_A15[3].f_A13[1]));
    fprintf(f, "NO P3/S19/S18/L16 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_L16));
    fprintf(f, "NO P3/S19/S18/L17 %zu\n", (size_t)offsetof(af_t_S19, f_S18.f_L17));
    fprintf(f, "NO P6/S30/S27/L22 %zu\n", (size_t)offsetof(af_t_S30, f_S27.f_L22));
    fprintf(f, "NO P6/S30/S27/L23 %zu\n", (size_t)offsetof(af_t_S30, f_S27.f_L23));
    fprintf(f, "NO P6/S30/S27/A25[0]/L24 %zu\n", (size_t)offsetof(af_t_S30, f_S27.f_A25[0]));
    fprintf(f, "NO P6/S30/S27/L26 %zu\n", (size_t)offsetof(af_t_S30, f_S27.f_L26));
    fprintf(f, "NO P6/S30/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[0]));
    fprintf(f, "NO P6/S30/A29[1]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[1]));
    fprintf(f, "NO P6/S30/A29[2]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[2]));
    fprintf(f, "NO P6/S30/A29[3]/L28 %zu\n", (size_t)offsetof(af_t_S30, f_A29[3]));
    fprintf(f, "NO P7/S53/A32[0]/L31 %zu\n", (size_t)offsetof(af_t_S53, f_A32[0]));
    fprintf(f, "NO P7/S53/A32[1]/L31 %zu\n", (size_t)offsetof(af_t_S53, f_A32[1]));
    fprintf(f, "NO P7/S53/A32[2]/L31 %zu\n", (size_t)offsetof(af_t_S53, f_A32[2]));
    fprintf(f, "NO P7/S53/S39/L33 %zu\n", (size_t)offsetof(af_t_S53, f_S39.f_L33));
    fprintf(f, "NO P7/S53/S39/L34 %zu\n", (size_t)offsetof(af_t_S53, f_S39.f_L34));
    fprintf(f, "NO P7/S53/S39/L35 %zu\n", (size_t)offsetof(af_t_S53, f_S39.f_L35));
    fprintf(f, "NO P7/S53/S39/L36 %zu\n", (size_t)offsetof(af_t_S53, f_S39.f_L36));
    fprintf(f, "NO P7/S53/S39/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S53, f_S39.f_A38[0]));
    fprintf(f, "NO P7/S53/S39/A38[1]/L37 %zu\n", (size_t)offsetof(af_t_S53, f_S39.f_A38[1]));
    fprintf(f, "NO P7/S53/L40 %zu\n", (size_t)offsetof(af_t_S53, f_L40));
    fprintf(f, "NO P7/S53/S52/L41 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_L41));
    fprintf(f, "NO P7/S53/S52/L42 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_L42));
    fprintf(f, "NO P7/S53/S52/S51/A44[0]/L43 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A44[0]));
    fprintf(f, "NO P7/S53/S52/S51/A44[1]/L43 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A44[1]));
    fprintf(f, "NO P7/S53/S52/S51/A44[2]/L43 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A44[2]));
    fprintf(f, "NO P7/S53/S52/S51/A44[3]/L43 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A44[3]));
    fprintf(f, "NO P7/S53/S52/S51/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A46[0]));
    fprintf(f, "NO P7/S53/S52/S51/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A46[1]));
    fprintf(f, "NO P7/S53/S52/S51/A46[2]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A46[2]));
    fprintf(f, "NO P7/S53/S52/S51/A46[3]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A46[3]));
    fprintf(f, "NO P7/S53/S52/S51/L47 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_L47));
    fprintf(f, "NO P7/S53/S52/S51/L48 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_L48));
    fprintf(f, "NO P7/S53/S52/S51/A50[0]/L49 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A50[0]));
    fprintf(f, "NO P10/S67/L56 %zu\n", (size_t)offsetof(af_t_S67, f_L56));
    fprintf(f, "NO P10/S67/A61[0]/S60/L57 %zu\n", (size_t)offsetof(af_t_S67, f_A61[0].f_L57));
    fprintf(f, "NO P10/S67/A61[0]/S60/L58 %zu\n", (size_t)offsetof(af_t_S67, f_A61[0].f_L58));
    fprintf(f, "NO P10/S67/A61[0]/S60/L59 %zu\n", (size_t)offsetof(af_t_S67, f_A61[0].f_L59));
    fprintf(f, "NO P10/S67/A61[1]/S60/L57 %zu\n", (size_t)offsetof(af_t_S67, f_A61[1].f_L57));
    fprintf(f, "NO P10/S67/A61[1]/S60/L58 %zu\n", (size_t)offsetof(af_t_S67, f_A61[1].f_L58));
    fprintf(f, "NO P10/S67/A61[1]/S60/L59 %zu\n", (size_t)offsetof(af_t_S67, f_A61[1].f_L59));
    fprintf(f, "NO P10/S67/L62 %zu\n", (size_t)offsetof(af_t_S67, f_L62));
    fprintf(f, "NO P10/S67/S65/A64[0]/L63 %zu\n", (size_t)offsetof(af_t_S67, f_S65.f_A64[0]));
    fprintf(f, "NO P10/S67/S65/A64[1]/L63 %zu\n", (size_t)offsetof(af_t_S67, f_S65.f_A64[1]));
    fprintf(f, "NO P10/S67/S65/A64[2]/L63 %zu\n", (size_t)offsetof(af_t_S67, f_S65.f_A64[2]));
    fprintf(f, "NO P10/S67/L66 %zu\n", (size_t)offsetof(af_t_S67, f_L66));
    fprintf(f, "NO P11/S69/L68 %zu\n", (size_t)offsetof(af_t_S69, f_L68));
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
    af_r = (int8_t)(p_P3.f_A15[3].f_A11[2]);
    return af_r;
}
