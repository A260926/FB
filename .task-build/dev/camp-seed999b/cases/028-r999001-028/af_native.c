/* AUTO-GENERATED native unit for case r999001-028. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S1 %zu %u\n", (size_t)sizeof(af_t_S1), (unsigned)_Alignof(af_t_S1));
    fprintf(f, "NL S4 %zu %u\n", (size_t)sizeof(af_t_S4), (unsigned)_Alignof(af_t_S4));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "NO P2/S4/L3 %zu\n", (size_t)offsetof(af_t_S4, f_L3));
    fprintf(f, "NO RET/S16/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S16, f_A7[0]));
    fprintf(f, "NO RET/S16/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S16, f_A7[1]));
    fprintf(f, "NO RET/S16/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S16, f_A7[2]));
    fprintf(f, "NO RET/S16/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S16, f_A9[0]));
    fprintf(f, "NO RET/S16/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S16, f_A9[1]));
    fprintf(f, "NO RET/S16/L10 %zu\n", (size_t)offsetof(af_t_S16, f_L10));
    fprintf(f, "NO RET/S16/L11 %zu\n", (size_t)offsetof(af_t_S16, f_L11));
    fprintf(f, "NO RET/S16/A13[0]/L12 %zu\n", (size_t)offsetof(af_t_S16, f_A13[0]));
    fprintf(f, "NO RET/S16/A13[1]/L12 %zu\n", (size_t)offsetof(af_t_S16, f_A13[1]));
    fprintf(f, "NO RET/S16/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S16, f_A15[0]));
    fprintf(f, "NO RET/S16/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S16, f_A15[1]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_R_t af_r;
    af_r.f_A7[0] = (uint64_t)((p_P2.f_L3) + (p_P3));
    af_r.f_A7[1] = (uint64_t)((p_P2.f_L3) + (p_P1));
    af_r.f_A7[2] = (uint64_t)((p_P3) + (2));
    af_r.f_A9[0] = (double)(p_P1);
    af_r.f_A9[1] = (double)((p_P2.f_L3) + (3));
    af_r.f_L10 = (uint64_t)((p_P3) + (2));
    af_r.f_L11 = (double)(p_P3);
    af_r.f_A13[0] = (float)(p_P0.f_L0);
    af_r.f_A13[1] = (float)((p_P3) + (p_P0.f_L0));
    af_r.f_A15[0] = (int32_t)((p_P1) + (3));
    af_r.f_A15[1] = (int32_t)(p_P3);
    return af_r;
}
