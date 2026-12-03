/* AUTO-GENERATED native unit for case r12345-010. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S6 %zu %u\n", (size_t)sizeof(af_t_S6), (unsigned)_Alignof(af_t_S6));
    fprintf(f, "NL S15 %zu %u\n", (size_t)sizeof(af_t_S15), (unsigned)_Alignof(af_t_S15));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S30 %zu %u\n", (size_t)sizeof(af_t_S30), (unsigned)_Alignof(af_t_S30));
    fprintf(f, "NL S27 %zu %u\n", (size_t)sizeof(af_t_S27), (unsigned)_Alignof(af_t_S27));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S52 %zu %u\n", (size_t)sizeof(af_t_S52), (unsigned)_Alignof(af_t_S52));
    fprintf(f, "NL S42 %zu %u\n", (size_t)sizeof(af_t_S42), (unsigned)_Alignof(af_t_S42));
    fprintf(f, "NL S51 %zu %u\n", (size_t)sizeof(af_t_S51), (unsigned)_Alignof(af_t_S51));
    fprintf(f, "NL S60 %zu %u\n", (size_t)sizeof(af_t_S60), (unsigned)_Alignof(af_t_S60));
    fprintf(f, "NL S66 %zu %u\n", (size_t)sizeof(af_t_S66), (unsigned)_Alignof(af_t_S66));
    fprintf(f, "NL S77 %zu %u\n", (size_t)sizeof(af_t_S77), (unsigned)_Alignof(af_t_S77));
    fprintf(f, "NO P1/S6/L1 %zu\n", (size_t)offsetof(af_t_S6, f_L1));
    fprintf(f, "NO P1/S6/L2 %zu\n", (size_t)offsetof(af_t_S6, f_L2));
    fprintf(f, "NO P1/S6/L3 %zu\n", (size_t)offsetof(af_t_S6, f_L3));
    fprintf(f, "NO P1/S6/L4 %zu\n", (size_t)offsetof(af_t_S6, f_L4));
    fprintf(f, "NO P1/S6/L5 %zu\n", (size_t)offsetof(af_t_S6, f_L5));
    fprintf(f, "NO P3/S15/L8 %zu\n", (size_t)offsetof(af_t_S15, f_L8));
    fprintf(f, "NO P3/S15/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S15, f_A10[0]));
    fprintf(f, "NO P3/S15/A10[1]/L9 %zu\n", (size_t)offsetof(af_t_S15, f_A10[1]));
    fprintf(f, "NO P3/S15/A12[0]/L11 %zu\n", (size_t)offsetof(af_t_S15, f_A12[0]));
    fprintf(f, "NO P3/S15/L13 %zu\n", (size_t)offsetof(af_t_S15, f_L13));
    fprintf(f, "NO P3/S15/L14 %zu\n", (size_t)offsetof(af_t_S15, f_L14));
    fprintf(f, "NO P4/S31/L16 %zu\n", (size_t)offsetof(af_t_S31, f_L16));
    fprintf(f, "NO P4/S31/S30/L17 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_L17));
    fprintf(f, "NO P4/S31/S30/L18 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_L18));
    fprintf(f, "NO P4/S31/S30/S27/A20[0]/L19 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_A20[0]));
    fprintf(f, "NO P4/S31/S30/S27/L21 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_L21));
    fprintf(f, "NO P4/S31/S30/S27/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_A23[0]));
    fprintf(f, "NO P4/S31/S30/S27/A23[1]/L22 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_A23[1]));
    fprintf(f, "NO P4/S31/S30/S27/L24 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_L24));
    fprintf(f, "NO P4/S31/S30/S27/A26[0]/L25 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_A26[0]));
    fprintf(f, "NO P4/S31/S30/S27/A26[1]/L25 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_A26[1]));
    fprintf(f, "NO P4/S31/S30/S27/A26[2]/L25 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_A26[2]));
    fprintf(f, "NO P4/S31/S30/S27/A26[3]/L25 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_S27.f_A26[3]));
    fprintf(f, "NO P4/S31/S30/A29[0]/L28 %zu\n", (size_t)offsetof(af_t_S31, f_S30.f_A29[0]));
    fprintf(f, "NO P5/S53/A33[0]/L32 %zu\n", (size_t)offsetof(af_t_S53, f_A33[0]));
    fprintf(f, "NO P5/S53/S52/A35[0]/L34 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_A35[0]));
    fprintf(f, "NO P5/S53/S52/L36 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_L36));
    fprintf(f, "NO P5/S53/S52/S42/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S42.f_A38[0]));
    fprintf(f, "NO P5/S53/S52/S42/A38[1]/L37 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S42.f_A38[1]));
    fprintf(f, "NO P5/S53/S52/S42/L39 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S42.f_L39));
    fprintf(f, "NO P5/S53/S52/S42/A41[0]/L40 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S42.f_A41[0]));
    fprintf(f, "NO P5/S53/S52/S42/A41[1]/L40 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S42.f_A41[1]));
    fprintf(f, "NO P5/S53/S52/S42/A41[2]/L40 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S42.f_A41[2]));
    fprintf(f, "NO P5/S53/S52/A44[0]/L43 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_A44[0]));
    fprintf(f, "NO P5/S53/S52/S51/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_L45));
    fprintf(f, "NO P5/S53/S52/S51/A47[0]/L46 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A47[0]));
    fprintf(f, "NO P5/S53/S52/S51/A49[0]/L48 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_A49[0]));
    fprintf(f, "NO P5/S53/S52/S51/L50 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_S51.f_L50));
    fprintf(f, "NO P8/S60/A57[0]/L56 %zu\n", (size_t)offsetof(af_t_S60, f_A57[0]));
    fprintf(f, "NO P8/S60/A57[1]/L56 %zu\n", (size_t)offsetof(af_t_S60, f_A57[1]));
    fprintf(f, "NO P8/S60/A57[2]/L56 %zu\n", (size_t)offsetof(af_t_S60, f_A57[2]));
    fprintf(f, "NO P8/S60/A57[3]/L56 %zu\n", (size_t)offsetof(af_t_S60, f_A57[3]));
    fprintf(f, "NO P8/S60/L58 %zu\n", (size_t)offsetof(af_t_S60, f_L58));
    fprintf(f, "NO P8/S60/L59 %zu\n", (size_t)offsetof(af_t_S60, f_L59));
    fprintf(f, "NO P10/S66/A63[0]/L62 %zu\n", (size_t)offsetof(af_t_S66, f_A63[0]));
    fprintf(f, "NO P10/S66/L64 %zu\n", (size_t)offsetof(af_t_S66, f_L64));
    fprintf(f, "NO P10/S66/L65 %zu\n", (size_t)offsetof(af_t_S66, f_L65));
    fprintf(f, "NO RET/S77/A68[0]/L67 %zu\n", (size_t)offsetof(af_t_S77, f_A68[0]));
    fprintf(f, "NO RET/S77/A68[1]/L67 %zu\n", (size_t)offsetof(af_t_S77, f_A68[1]));
    fprintf(f, "NO RET/S77/A68[2]/L67 %zu\n", (size_t)offsetof(af_t_S77, f_A68[2]));
    fprintf(f, "NO RET/S77/A70[0]/L69 %zu\n", (size_t)offsetof(af_t_S77, f_A70[0]));
    fprintf(f, "NO RET/S77/A70[1]/L69 %zu\n", (size_t)offsetof(af_t_S77, f_A70[1]));
    fprintf(f, "NO RET/S77/L71 %zu\n", (size_t)offsetof(af_t_S77, f_L71));
    fprintf(f, "NO RET/S77/L72 %zu\n", (size_t)offsetof(af_t_S77, f_L72));
    fprintf(f, "NO RET/S77/A74[0]/L73 %zu\n", (size_t)offsetof(af_t_S77, f_A74[0]));
    fprintf(f, "NO RET/S77/A74[1]/L73 %zu\n", (size_t)offsetof(af_t_S77, f_A74[1]));
    fprintf(f, "NO RET/S77/A76[0]/L75 %zu\n", (size_t)offsetof(af_t_S77, f_A76[0]));
    fprintf(f, "NO RET/S77/A76[1]/L75 %zu\n", (size_t)offsetof(af_t_S77, f_A76[1]));
    fprintf(f, "NO RET/S77/A76[2]/L75 %zu\n", (size_t)offsetof(af_t_S77, f_A76[2]));
    fprintf(f, "NO RET/S77/A76[3]/L75 %zu\n", (size_t)offsetof(af_t_S77, f_A76[3]));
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
    af_r.f_A68[0] = (uint64_t)((p_P0) + (p_P8.f_L59));
    af_r.f_A68[1] = (uint64_t)((p_P4.f_S30.f_L17) + (3));
    af_r.f_A68[2] = (uint64_t)((p_P10.f_A63[0]) + (3));
    af_r.f_A70[0] = (double)((p_P4.f_S30.f_S27.f_L24) + (p_P4.f_S30.f_S27.f_A26[3]));
    af_r.f_A70[1] = (double)((p_P4.f_S30.f_S27.f_A23[0]) + (p_P3.f_A10[0]));
    af_r.f_L71 = (uint64_t)(p_P4.f_S30.f_S27.f_L24);
    af_r.f_L72 = (double)((p_P1.f_L2) + (1));
    af_r.f_A74[0] = (float)((p_P3.f_L8) + (p_P4.f_L16));
    af_r.f_A74[1] = (float)(p_P3.f_A10[0]);
    af_r.f_A76[0] = (int32_t)(p_P3.f_L13);
    af_r.f_A76[1] = (int32_t)((p_P8.f_A57[2]) + (1));
    af_r.f_A76[2] = (int32_t)(p_P8.f_A57[0]);
    af_r.f_A76[3] = (int32_t)((p_P10.f_A63[0]) + (1));
    return af_r;
}
