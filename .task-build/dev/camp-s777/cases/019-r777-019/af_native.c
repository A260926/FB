/* AUTO-GENERATED native unit for case r777-019. */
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
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S36 %zu %u\n", (size_t)sizeof(af_t_S36), (unsigned)_Alignof(af_t_S36));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NO P1/S2/L1 %zu\n", (size_t)offsetof(af_t_S2, f_L1));
    fprintf(f, "NO P2/S5/L3 %zu\n", (size_t)offsetof(af_t_S5, f_L3));
    fprintf(f, "NO P2/S5/L4 %zu\n", (size_t)offsetof(af_t_S5, f_L4));
    fprintf(f, "NO P5/S11/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[0]));
    fprintf(f, "NO P5/S11/S10/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[1]));
    fprintf(f, "NO P5/S11/S10/A9[2]/L8 %zu\n", (size_t)offsetof(af_t_S11, f_S10.f_A9[2]));
    fprintf(f, "NO P7/S25/S18/L13 %zu\n", (size_t)offsetof(af_t_S25, f_S18.f_L13));
    fprintf(f, "NO P7/S25/S18/L14 %zu\n", (size_t)offsetof(af_t_S25, f_S18.f_L14));
    fprintf(f, "NO P7/S25/S18/A16[0]/L15 %zu\n", (size_t)offsetof(af_t_S25, f_S18.f_A16[0]));
    fprintf(f, "NO P7/S25/S18/A16[1]/L15 %zu\n", (size_t)offsetof(af_t_S25, f_S18.f_A16[1]));
    fprintf(f, "NO P7/S25/S18/L17 %zu\n", (size_t)offsetof(af_t_S25, f_S18.f_L17));
    fprintf(f, "NO P7/S25/S22/L19 %zu\n", (size_t)offsetof(af_t_S25, f_S22.f_L19));
    fprintf(f, "NO P7/S25/S22/L20 %zu\n", (size_t)offsetof(af_t_S25, f_S22.f_L20));
    fprintf(f, "NO P7/S25/S22/L21 %zu\n", (size_t)offsetof(af_t_S25, f_S22.f_L21));
    fprintf(f, "NO P7/S25/L23 %zu\n", (size_t)offsetof(af_t_S25, f_L23));
    fprintf(f, "NO P7/S25/L24 %zu\n", (size_t)offsetof(af_t_S25, f_L24));
    fprintf(f, "NO P8/S28/A27[0]/L26 %zu\n", (size_t)offsetof(af_t_S28, f_A27[0]));
    fprintf(f, "NO P8/S28/A27[1]/L26 %zu\n", (size_t)offsetof(af_t_S28, f_A27[1]));
    fprintf(f, "NO P8/S28/A27[2]/L26 %zu\n", (size_t)offsetof(af_t_S28, f_A27[2]));
    fprintf(f, "NO P9/S33/L29 %zu\n", (size_t)offsetof(af_t_S33, f_L29));
    fprintf(f, "NO P9/S33/L30 %zu\n", (size_t)offsetof(af_t_S33, f_L30));
    fprintf(f, "NO P9/S33/L31 %zu\n", (size_t)offsetof(af_t_S33, f_L31));
    fprintf(f, "NO P9/S33/L32 %zu\n", (size_t)offsetof(af_t_S33, f_L32));
    fprintf(f, "NO P10/S36/L34 %zu\n", (size_t)offsetof(af_t_S36, f_L34));
    fprintf(f, "NO P10/S36/L35 %zu\n", (size_t)offsetof(af_t_S36, f_L35));
    fprintf(f, "NO RET/S43/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S43, f_A38[0]));
    fprintf(f, "NO RET/S43/A38[1]/L37 %zu\n", (size_t)offsetof(af_t_S43, f_A38[1]));
    fprintf(f, "NO RET/S43/A38[2]/L37 %zu\n", (size_t)offsetof(af_t_S43, f_A38[2]));
    fprintf(f, "NO RET/S43/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S43, f_A40[0]));
    fprintf(f, "NO RET/S43/A40[1]/L39 %zu\n", (size_t)offsetof(af_t_S43, f_A40[1]));
    fprintf(f, "NO RET/S43/L41 %zu\n", (size_t)offsetof(af_t_S43, f_L41));
    fprintf(f, "NO RET/S43/L42 %zu\n", (size_t)offsetof(af_t_S43, f_L42));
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
    af_r.f_A38[0] = (uint16_t)(p_P7.f_S18.f_L14);
    af_r.f_A38[1] = (uint16_t)(p_P5.f_S10.f_A9[1]);
    af_r.f_A38[2] = (uint16_t)((p_P8.f_A27[0]) + (2));
    af_r.f_A40[0] = (uint16_t)((p_P7.f_S18.f_L17) + (3));
    af_r.f_A40[1] = (uint16_t)((p_P4) + (p_P7.f_S18.f_A16[1]));
    af_r.f_L41 = (int32_t)((p_P7.f_S22.f_L20) + (3));
    af_r.f_L42 = (uint16_t)((p_P7.f_S22.f_L20) + (2));
    return af_r;
}
