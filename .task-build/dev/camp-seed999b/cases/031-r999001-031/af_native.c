/* AUTO-GENERATED native unit for case r999001-031. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S2 %zu %u\n", (size_t)sizeof(af_t_S2), (unsigned)_Alignof(af_t_S2));
    fprintf(f, "NL S23 %zu %u\n", (size_t)sizeof(af_t_S23), (unsigned)_Alignof(af_t_S23));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S19 %zu %u\n", (size_t)sizeof(af_t_S19), (unsigned)_Alignof(af_t_S19));
    fprintf(f, "NL S37 %zu %u\n", (size_t)sizeof(af_t_S37), (unsigned)_Alignof(af_t_S37));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NL S52 %zu %u\n", (size_t)sizeof(af_t_S52), (unsigned)_Alignof(af_t_S52));
    fprintf(f, "NL S50 %zu %u\n", (size_t)sizeof(af_t_S50), (unsigned)_Alignof(af_t_S50));
    fprintf(f, "NO P0/S2/L0 %zu\n", (size_t)offsetof(af_t_S2, f_L0));
    fprintf(f, "NO P0/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO P2/S23/L4 %zu\n", (size_t)offsetof(af_t_S23, f_L4));
    fprintf(f, "NO P2/S23/L5 %zu\n", (size_t)offsetof(af_t_S23, f_L5));
    fprintf(f, "NO P2/S23/L6 %zu\n", (size_t)offsetof(af_t_S23, f_L6));
    fprintf(f, "NO P2/S23/L7 %zu\n", (size_t)offsetof(af_t_S23, f_L7));
    fprintf(f, "NO P2/S23/S22/L8 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_L8));
    fprintf(f, "NO P2/S23/S22/S11/L9 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S11.f_L9));
    fprintf(f, "NO P2/S23/S22/S11/L10 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S11.f_L10));
    fprintf(f, "NO P2/S23/S22/L12 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_L12));
    fprintf(f, "NO P2/S23/S22/S19/L13 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_L13));
    fprintf(f, "NO P2/S23/S22/S19/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_A15[0]));
    fprintf(f, "NO P2/S23/S22/S19/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_A15[1]));
    fprintf(f, "NO P2/S23/S22/S19/A15[2]/L14 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_A15[2]));
    fprintf(f, "NO P2/S23/S22/S19/A15[3]/L14 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_A15[3]));
    fprintf(f, "NO P2/S23/S22/S19/L16 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_L16));
    fprintf(f, "NO P2/S23/S22/S19/A18[0]/L17 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_A18[0]));
    fprintf(f, "NO P2/S23/S22/S19/A18[1]/L17 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_A18[1]));
    fprintf(f, "NO P2/S23/S22/S19/A18[2]/L17 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_S19.f_A18[2]));
    fprintf(f, "NO P2/S23/S22/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_A21[0]));
    fprintf(f, "NO P2/S23/S22/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S23, f_S22.f_A21[1]));
    fprintf(f, "NO P4/S37/L25 %zu\n", (size_t)offsetof(af_t_S37, f_L25));
    fprintf(f, "NO P4/S37/L26 %zu\n", (size_t)offsetof(af_t_S37, f_L26));
    fprintf(f, "NO P4/S37/A32[0]/S31/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S37, f_A32[0].f_A28[0]));
    fprintf(f, "NO P4/S37/A32[0]/S31/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[0].f_A30[0]));
    fprintf(f, "NO P4/S37/A32[0]/S31/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[0].f_A30[1]));
    fprintf(f, "NO P4/S37/A32[0]/S31/A30[2]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[0].f_A30[2]));
    fprintf(f, "NO P4/S37/A32[1]/S31/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S37, f_A32[1].f_A28[0]));
    fprintf(f, "NO P4/S37/A32[1]/S31/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[1].f_A30[0]));
    fprintf(f, "NO P4/S37/A32[1]/S31/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[1].f_A30[1]));
    fprintf(f, "NO P4/S37/A32[1]/S31/A30[2]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[1].f_A30[2]));
    fprintf(f, "NO P4/S37/A32[2]/S31/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S37, f_A32[2].f_A28[0]));
    fprintf(f, "NO P4/S37/A32[2]/S31/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[2].f_A30[0]));
    fprintf(f, "NO P4/S37/A32[2]/S31/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[2].f_A30[1]));
    fprintf(f, "NO P4/S37/A32[2]/S31/A30[2]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[2].f_A30[2]));
    fprintf(f, "NO P4/S37/A32[3]/S31/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S37, f_A32[3].f_A28[0]));
    fprintf(f, "NO P4/S37/A32[3]/S31/A30[0]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[3].f_A30[0]));
    fprintf(f, "NO P4/S37/A32[3]/S31/A30[1]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[3].f_A30[1]));
    fprintf(f, "NO P4/S37/A32[3]/S31/A30[2]/L29 %zu\n", (size_t)offsetof(af_t_S37, f_A32[3].f_A30[2]));
    fprintf(f, "NO P4/S37/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S37, f_A34[0]));
    fprintf(f, "NO P4/S37/A34[1]/L33 %zu\n", (size_t)offsetof(af_t_S37, f_A34[1]));
    fprintf(f, "NO P4/S37/A34[2]/L33 %zu\n", (size_t)offsetof(af_t_S37, f_A34[2]));
    fprintf(f, "NO P4/S37/A36[0]/L35 %zu\n", (size_t)offsetof(af_t_S37, f_A36[0]));
    fprintf(f, "NO P4/S37/A36[1]/L35 %zu\n", (size_t)offsetof(af_t_S37, f_A36[1]));
    fprintf(f, "NO P4/S37/A36[2]/L35 %zu\n", (size_t)offsetof(af_t_S37, f_A36[2]));
    fprintf(f, "NO P5/S39/L38 %zu\n", (size_t)offsetof(af_t_S39, f_L38));
    fprintf(f, "NO P6/S43/L40 %zu\n", (size_t)offsetof(af_t_S43, f_L40));
    fprintf(f, "NO P6/S43/L41 %zu\n", (size_t)offsetof(af_t_S43, f_L41));
    fprintf(f, "NO P6/S43/L42 %zu\n", (size_t)offsetof(af_t_S43, f_L42));
    fprintf(f, "NO RET/S52/A45[0]/L44 %zu\n", (size_t)offsetof(af_t_S52, f_A45[0]));
    fprintf(f, "NO RET/S52/A45[1]/L44 %zu\n", (size_t)offsetof(af_t_S52, f_A45[1]));
    fprintf(f, "NO RET/S52/A45[2]/L44 %zu\n", (size_t)offsetof(af_t_S52, f_A45[2]));
    fprintf(f, "NO RET/S52/L46 %zu\n", (size_t)offsetof(af_t_S52, f_L46));
    fprintf(f, "NO RET/S52/L47 %zu\n", (size_t)offsetof(af_t_S52, f_L47));
    fprintf(f, "NO RET/S52/S50/L48 %zu\n", (size_t)offsetof(af_t_S52, f_S50.f_L48));
    fprintf(f, "NO RET/S52/S50/L49 %zu\n", (size_t)offsetof(af_t_S52, f_S50.f_L49));
    fprintf(f, "NO RET/S52/L51 %zu\n", (size_t)offsetof(af_t_S52, f_L51));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;
af_arg_P6_t af_obs_P6;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_R_t af_r;
    af_r.f_A45[0] = (int8_t)((p_P2.f_S22.f_S19.f_A15[1]) + (1));
    af_r.f_A45[1] = (int8_t)((p_P2.f_L4) + (p_P4.f_A32[0].f_A30[0]));
    af_r.f_A45[2] = (int8_t)(p_P4.f_A32[3].f_A30[0]);
    af_r.f_L46 = (float)((p_P5.f_L38) + (p_P4.f_A32[3].f_A30[2]));
    af_r.f_L47 = (float)(p_P0.f_L0);
    af_r.f_S50.f_L48 = (int32_t)(p_P4.f_L25);
    af_r.f_S50.f_L49 = (int8_t)((p_P3) + (p_P2.f_S22.f_S19.f_A15[0]));
    af_r.f_L51 = (uint16_t)(p_P4.f_A32[1].f_A30[1]);
    return af_r;
}
