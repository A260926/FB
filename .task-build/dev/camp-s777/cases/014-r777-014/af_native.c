/* AUTO-GENERATED native unit for case r777-014. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S8 %zu %u\n", (size_t)sizeof(af_t_S8), (unsigned)_Alignof(af_t_S8));
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S3 %zu %u\n", (size_t)sizeof(af_t_S3), (unsigned)_Alignof(af_t_S3));
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S29 %zu %u\n", (size_t)sizeof(af_t_S29), (unsigned)_Alignof(af_t_S29));
    fprintf(f, "NL S22 %zu %u\n", (size_t)sizeof(af_t_S22), (unsigned)_Alignof(af_t_S22));
    fprintf(f, "NL S28 %zu %u\n", (size_t)sizeof(af_t_S28), (unsigned)_Alignof(af_t_S28));
    fprintf(f, "NL S40 %zu %u\n", (size_t)sizeof(af_t_S40), (unsigned)_Alignof(af_t_S40));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S38 %zu %u\n", (size_t)sizeof(af_t_S38), (unsigned)_Alignof(af_t_S38));
    fprintf(f, "NL S46 %zu %u\n", (size_t)sizeof(af_t_S46), (unsigned)_Alignof(af_t_S46));
    fprintf(f, "NL S44 %zu %u\n", (size_t)sizeof(af_t_S44), (unsigned)_Alignof(af_t_S44));
    fprintf(f, "NL S58 %zu %u\n", (size_t)sizeof(af_t_S58), (unsigned)_Alignof(af_t_S58));
    fprintf(f, "NO P1/S8/L1 %zu\n", (size_t)offsetof(af_t_S8, f_L1));
    fprintf(f, "NO P1/S8/S5/S3/L2 %zu\n", (size_t)offsetof(af_t_S8, f_S5.f_S3.f_L2));
    fprintf(f, "NO P1/S8/S5/L4 %zu\n", (size_t)offsetof(af_t_S8, f_S5.f_L4));
    fprintf(f, "NO P1/S8/L6 %zu\n", (size_t)offsetof(af_t_S8, f_L6));
    fprintf(f, "NO P1/S8/L7 %zu\n", (size_t)offsetof(af_t_S8, f_L7));
    fprintf(f, "NO P6/S18/L13 %zu\n", (size_t)offsetof(af_t_S18, f_L13));
    fprintf(f, "NO P6/S18/S15/L14 %zu\n", (size_t)offsetof(af_t_S18, f_S15.f_L14));
    fprintf(f, "NO P6/S18/L16 %zu\n", (size_t)offsetof(af_t_S18, f_L16));
    fprintf(f, "NO P6/S18/L17 %zu\n", (size_t)offsetof(af_t_S18, f_L17));
    fprintf(f, "NO P7/S29/S22/L19 %zu\n", (size_t)offsetof(af_t_S29, f_S22.f_L19));
    fprintf(f, "NO P7/S29/S22/L20 %zu\n", (size_t)offsetof(af_t_S29, f_S22.f_L20));
    fprintf(f, "NO P7/S29/S22/L21 %zu\n", (size_t)offsetof(af_t_S29, f_S22.f_L21));
    fprintf(f, "NO P7/S29/A24[0]/L23 %zu\n", (size_t)offsetof(af_t_S29, f_A24[0]));
    fprintf(f, "NO P7/S29/A24[1]/L23 %zu\n", (size_t)offsetof(af_t_S29, f_A24[1]));
    fprintf(f, "NO P7/S29/A24[2]/L23 %zu\n", (size_t)offsetof(af_t_S29, f_A24[2]));
    fprintf(f, "NO P7/S29/A24[3]/L23 %zu\n", (size_t)offsetof(af_t_S29, f_A24[3]));
    fprintf(f, "NO P7/S29/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S29, f_A26[0]));
    fprintf(f, "NO P7/S29/A26[1]/L25 %zu\n", (size_t)offsetof(af_t_S29, f_A26[1]));
    fprintf(f, "NO P7/S29/A26[2]/L25 %zu\n", (size_t)offsetof(af_t_S29, f_A26[2]));
    fprintf(f, "NO P7/S29/A26[3]/L25 %zu\n", (size_t)offsetof(af_t_S29, f_A26[3]));
    fprintf(f, "NO P7/S29/S28/L27 %zu\n", (size_t)offsetof(af_t_S29, f_S28.f_L27));
    fprintf(f, "NO P8/S40/A34[0]/S33/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A34[0].f_A31[0]));
    fprintf(f, "NO P8/S40/A34[0]/S33/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A34[0].f_A31[1]));
    fprintf(f, "NO P8/S40/A34[0]/S33/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A34[0].f_A31[2]));
    fprintf(f, "NO P8/S40/A34[0]/S33/A31[3]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A34[0].f_A31[3]));
    fprintf(f, "NO P8/S40/A34[0]/S33/L32 %zu\n", (size_t)offsetof(af_t_S40, f_A34[0].f_L32));
    fprintf(f, "NO P8/S40/A34[1]/S33/A31[0]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A34[1].f_A31[0]));
    fprintf(f, "NO P8/S40/A34[1]/S33/A31[1]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A34[1].f_A31[1]));
    fprintf(f, "NO P8/S40/A34[1]/S33/A31[2]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A34[1].f_A31[2]));
    fprintf(f, "NO P8/S40/A34[1]/S33/A31[3]/L30 %zu\n", (size_t)offsetof(af_t_S40, f_A34[1].f_A31[3]));
    fprintf(f, "NO P8/S40/A34[1]/S33/L32 %zu\n", (size_t)offsetof(af_t_S40, f_A34[1].f_L32));
    fprintf(f, "NO P8/S40/A39[0]/S38/L35 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_L35));
    fprintf(f, "NO P8/S40/A39[0]/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A37[0]));
    fprintf(f, "NO P8/S40/A39[0]/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[0].f_A37[1]));
    fprintf(f, "NO P8/S40/A39[1]/S38/L35 %zu\n", (size_t)offsetof(af_t_S40, f_A39[1].f_L35));
    fprintf(f, "NO P8/S40/A39[1]/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[1].f_A37[0]));
    fprintf(f, "NO P8/S40/A39[1]/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[1].f_A37[1]));
    fprintf(f, "NO P8/S40/A39[2]/S38/L35 %zu\n", (size_t)offsetof(af_t_S40, f_A39[2].f_L35));
    fprintf(f, "NO P8/S40/A39[2]/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[2].f_A37[0]));
    fprintf(f, "NO P8/S40/A39[2]/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[2].f_A37[1]));
    fprintf(f, "NO P8/S40/A39[3]/S38/L35 %zu\n", (size_t)offsetof(af_t_S40, f_A39[3].f_L35));
    fprintf(f, "NO P8/S40/A39[3]/S38/A37[0]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[3].f_A37[0]));
    fprintf(f, "NO P8/S40/A39[3]/S38/A37[1]/L36 %zu\n", (size_t)offsetof(af_t_S40, f_A39[3].f_A37[1]));
    fprintf(f, "NO P9/S46/A45[0]/S44/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S46, f_A45[0].f_A42[0]));
    fprintf(f, "NO P9/S46/A45[0]/S44/L43 %zu\n", (size_t)offsetof(af_t_S46, f_A45[0].f_L43));
    fprintf(f, "NO P9/S46/A45[1]/S44/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S46, f_A45[1].f_A42[0]));
    fprintf(f, "NO P9/S46/A45[1]/S44/L43 %zu\n", (size_t)offsetof(af_t_S46, f_A45[1].f_L43));
    fprintf(f, "NO P9/S46/A45[2]/S44/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S46, f_A45[2].f_A42[0]));
    fprintf(f, "NO P9/S46/A45[2]/S44/L43 %zu\n", (size_t)offsetof(af_t_S46, f_A45[2].f_L43));
    fprintf(f, "NO P9/S46/A45[3]/S44/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S46, f_A45[3].f_A42[0]));
    fprintf(f, "NO P9/S46/A45[3]/S44/L43 %zu\n", (size_t)offsetof(af_t_S46, f_A45[3].f_L43));
    fprintf(f, "NO RET/S58/A49[0]/L48 %zu\n", (size_t)offsetof(af_t_S58, f_A49[0]));
    fprintf(f, "NO RET/S58/A49[1]/L48 %zu\n", (size_t)offsetof(af_t_S58, f_A49[1]));
    fprintf(f, "NO RET/S58/A49[2]/L48 %zu\n", (size_t)offsetof(af_t_S58, f_A49[2]));
    fprintf(f, "NO RET/S58/A49[3]/L48 %zu\n", (size_t)offsetof(af_t_S58, f_A49[3]));
    fprintf(f, "NO RET/S58/A51[0]/L50 %zu\n", (size_t)offsetof(af_t_S58, f_A51[0]));
    fprintf(f, "NO RET/S58/A51[1]/L50 %zu\n", (size_t)offsetof(af_t_S58, f_A51[1]));
    fprintf(f, "NO RET/S58/A51[2]/L50 %zu\n", (size_t)offsetof(af_t_S58, f_A51[2]));
    fprintf(f, "NO RET/S58/L52 %zu\n", (size_t)offsetof(af_t_S58, f_L52));
    fprintf(f, "NO RET/S58/L53 %zu\n", (size_t)offsetof(af_t_S58, f_L53));
    fprintf(f, "NO RET/S58/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S58, f_A55[0]));
    fprintf(f, "NO RET/S58/A55[1]/L54 %zu\n", (size_t)offsetof(af_t_S58, f_A55[1]));
    fprintf(f, "NO RET/S58/A55[2]/L54 %zu\n", (size_t)offsetof(af_t_S58, f_A55[2]));
    fprintf(f, "NO RET/S58/A57[0]/L56 %zu\n", (size_t)offsetof(af_t_S58, f_A57[0]));
    fprintf(f, "NO RET/S58/A57[1]/L56 %zu\n", (size_t)offsetof(af_t_S58, f_A57[1]));
    fprintf(f, "NO RET/S58/A57[2]/L56 %zu\n", (size_t)offsetof(af_t_S58, f_A57[2]));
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
    af_r.f_A49[0] = (uint64_t)(p_P9.f_A45[1].f_L43);
    af_r.f_A49[1] = (uint64_t)((p_P9.f_A45[0].f_L43) + (p_P8.f_A39[0].f_A37[1]));
    af_r.f_A49[2] = (uint64_t)((p_P7.f_A26[2]) + (2));
    af_r.f_A49[3] = (uint64_t)((p_P1.f_S5.f_L4) + (3));
    af_r.f_A51[0] = (double)((p_P6.f_L17) + (3));
    af_r.f_A51[1] = (double)((p_P9.f_A45[3].f_A42[0]) + (1));
    af_r.f_A51[2] = (double)((p_P7.f_A24[2]) + (p_P9.f_A45[1].f_A42[0]));
    af_r.f_L52 = (uint64_t)((p_P3) + (1));
    af_r.f_L53 = (double)((p_P8.f_A34[0].f_A31[3]) + (3));
    af_r.f_A55[0] = (float)(p_P7.f_A26[2]);
    af_r.f_A55[1] = (float)(p_P8.f_A34[0].f_A31[1]);
    af_r.f_A55[2] = (float)((p_P6.f_L16) + (1));
    af_r.f_A57[0] = (int32_t)((p_P8.f_A34[1].f_A31[3]) + (2));
    af_r.f_A57[1] = (int32_t)((p_P9.f_A45[2].f_L43) + (p_P8.f_A39[1].f_A37[1]));
    af_r.f_A57[2] = (int32_t)((p_P8.f_A39[2].f_A37[0]) + (3));
    return af_r;
}
