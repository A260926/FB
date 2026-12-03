/* AUTO-GENERATED native unit for case r2026-023. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S17 %zu %u\n", (size_t)sizeof(af_t_S17), (unsigned)_Alignof(af_t_S17));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S45 %zu %u\n", (size_t)sizeof(af_t_S45), (unsigned)_Alignof(af_t_S45));
    fprintf(f, "NL S43 %zu %u\n", (size_t)sizeof(af_t_S43), (unsigned)_Alignof(af_t_S43));
    fprintf(f, "NL S56 %zu %u\n", (size_t)sizeof(af_t_S56), (unsigned)_Alignof(af_t_S56));
    fprintf(f, "NO P2/S10/S5/L2 %zu\n", (size_t)offsetof(af_t_S10, f_S5.f_L2));
    fprintf(f, "NO P2/S10/S5/A4[0]/L3 %zu\n", (size_t)offsetof(af_t_S10, f_S5.f_A4[0]));
    fprintf(f, "NO P2/S10/L6 %zu\n", (size_t)offsetof(af_t_S10, f_L6));
    fprintf(f, "NO P2/S10/L7 %zu\n", (size_t)offsetof(af_t_S10, f_L7));
    fprintf(f, "NO P2/S10/L8 %zu\n", (size_t)offsetof(af_t_S10, f_L8));
    fprintf(f, "NO P2/S10/L9 %zu\n", (size_t)offsetof(af_t_S10, f_L9));
    fprintf(f, "NO P3/S17/L11 %zu\n", (size_t)offsetof(af_t_S17, f_L11));
    fprintf(f, "NO P3/S17/L12 %zu\n", (size_t)offsetof(af_t_S17, f_L12));
    fprintf(f, "NO P3/S17/A14[0]/L13 %zu\n", (size_t)offsetof(af_t_S17, f_A14[0]));
    fprintf(f, "NO P3/S17/A14[1]/L13 %zu\n", (size_t)offsetof(af_t_S17, f_A14[1]));
    fprintf(f, "NO P3/S17/A14[2]/L13 %zu\n", (size_t)offsetof(af_t_S17, f_A14[2]));
    fprintf(f, "NO P3/S17/L15 %zu\n", (size_t)offsetof(af_t_S17, f_L15));
    fprintf(f, "NO P3/S17/L16 %zu\n", (size_t)offsetof(af_t_S17, f_L16));
    fprintf(f, "NO P4/S22/L18 %zu\n", (size_t)offsetof(af_t_S22, f_L18));
    fprintf(f, "NO P4/S22/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S22, f_A20[0]));
    fprintf(f, "NO P4/S22/A20[1]/L19 %zu\n", (size_t)offsetof(af_t_S22, f_A20[1]));
    fprintf(f, "NO P4/S22/A20[2]/L19 %zu\n", (size_t)offsetof(af_t_S22, f_A20[2]));
    fprintf(f, "NO P4/S22/L21 %zu\n", (size_t)offsetof(af_t_S22, f_L21));
    fprintf(f, "NO P5/S33/A31[0]/S30/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_A24[0]));
    fprintf(f, "NO P5/S33/A31[0]/S30/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_A24[1]));
    fprintf(f, "NO P5/S33/A31[0]/S30/A24[2]/L23 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_A24[2]));
    fprintf(f, "NO P5/S33/A31[0]/S30/L25 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_L25));
    fprintf(f, "NO P5/S33/A31[0]/S30/L26 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_L26));
    fprintf(f, "NO P5/S33/A31[0]/S30/A28[0]/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_A28[0]));
    fprintf(f, "NO P5/S33/A31[0]/S30/A28[1]/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_A28[1]));
    fprintf(f, "NO P5/S33/A31[0]/S30/A28[2]/L27 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_A28[2]));
    fprintf(f, "NO P5/S33/A31[0]/S30/L29 %zu\n", (size_t)offsetof(af_t_S33, f_A31[0].f_L29));
    fprintf(f, "NO P5/S33/L32 %zu\n", (size_t)offsetof(af_t_S33, f_L32));
    fprintf(f, "NO P6/S45/L34 %zu\n", (size_t)offsetof(af_t_S45, f_L34));
    fprintf(f, "NO P6/S45/A44[0]/S43/L35 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0].f_L35));
    fprintf(f, "NO P6/S45/A44[0]/S43/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0].f_A37[0]));
    fprintf(f, "NO P6/S45/A44[0]/S43/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0].f_A37[1]));
    fprintf(f, "NO P6/S45/A44[0]/S43/A37[2]/L36 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0].f_A37[2]));
    fprintf(f, "NO P6/S45/A44[0]/S43/A37[3]/L36 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0].f_A37[3]));
    fprintf(f, "NO P6/S45/A44[0]/S43/A39[0]/L38 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0].f_A39[0]));
    fprintf(f, "NO P6/S45/A44[0]/S43/L40 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0].f_L40));
    fprintf(f, "NO P6/S45/A44[0]/S43/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S45, f_A44[0].f_A42[0]));
    fprintf(f, "NO RET/S56/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S56, f_A47[0]));
    fprintf(f, "NO RET/S56/A47[1]/L46 %zu\n", (size_t)offsetof(af_t_S56, f_A47[1]));
    fprintf(f, "NO RET/S56/A47[2]/L46 %zu\n", (size_t)offsetof(af_t_S56, f_A47[2]));
    fprintf(f, "NO RET/S56/A47[3]/L46 %zu\n", (size_t)offsetof(af_t_S56, f_A47[3]));
    fprintf(f, "NO RET/S56/A49[0]/L48 %zu\n", (size_t)offsetof(af_t_S56, f_A49[0]));
    fprintf(f, "NO RET/S56/A49[1]/L48 %zu\n", (size_t)offsetof(af_t_S56, f_A49[1]));
    fprintf(f, "NO RET/S56/L50 %zu\n", (size_t)offsetof(af_t_S56, f_L50));
    fprintf(f, "NO RET/S56/L51 %zu\n", (size_t)offsetof(af_t_S56, f_L51));
    fprintf(f, "NO RET/S56/A53[0]/L52 %zu\n", (size_t)offsetof(af_t_S56, f_A53[0]));
    fprintf(f, "NO RET/S56/A53[1]/L52 %zu\n", (size_t)offsetof(af_t_S56, f_A53[1]));
    fprintf(f, "NO RET/S56/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S56, f_A55[0]));
    fprintf(f, "NO RET/S56/A55[1]/L54 %zu\n", (size_t)offsetof(af_t_S56, f_A55[1]));
    fprintf(f, "NO RET/S56/A55[2]/L54 %zu\n", (size_t)offsetof(af_t_S56, f_A55[2]));
    fprintf(f, "NO RET/S56/A55[3]/L54 %zu\n", (size_t)offsetof(af_t_S56, f_A55[3]));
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
    af_r.f_A47[0] = (uint64_t)((p_P2.f_L9) + (p_P3.f_A14[1]));
    af_r.f_A47[1] = (uint64_t)((p_P6.f_A44[0].f_A42[0]) + (p_P3.f_L12));
    af_r.f_A47[2] = (uint64_t)(p_P5.f_A31[0].f_A24[2]);
    af_r.f_A47[3] = (uint64_t)(p_P5.f_A31[0].f_A28[0]);
    af_r.f_A49[0] = (double)((p_P5.f_A31[0].f_A28[2]) + (3));
    af_r.f_A49[1] = (double)(p_P6.f_L34);
    af_r.f_L50 = (uint64_t)(p_P6.f_A44[0].f_L40);
    af_r.f_L51 = (double)((p_P2.f_L9) + (2));
    af_r.f_A53[0] = (float)(p_P3.f_L16);
    af_r.f_A53[1] = (float)((p_P6.f_A44[0].f_A39[0]) + (p_P5.f_A31[0].f_A28[1]));
    af_r.f_A55[0] = (int32_t)((p_P4.f_A20[0]) + (1));
    af_r.f_A55[1] = (int32_t)(p_P5.f_A31[0].f_A28[1]);
    af_r.f_A55[2] = (int32_t)(p_P2.f_S5.f_L2);
    af_r.f_A55[3] = (int32_t)((p_P4.f_L21) + (p_P5.f_A31[0].f_A28[0]));
    return af_r;
}
