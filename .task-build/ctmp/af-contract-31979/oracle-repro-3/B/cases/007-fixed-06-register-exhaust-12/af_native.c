/* AUTO-GENERATED native unit for case fixed-06-register-exhaust-12. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL E8S %zu %u\n", (size_t)sizeof(af_t_E8S), (unsigned)_Alignof(af_t_E8S));
    fprintf(f, "NL E9F %zu %u\n", (size_t)sizeof(af_t_E9F), (unsigned)_Alignof(af_t_E9F));
    fprintf(f, "NL E10D %zu %u\n", (size_t)sizeof(af_t_E10D), (unsigned)_Alignof(af_t_E10D));
    fprintf(f, "NL E11B %zu %u\n", (size_t)sizeof(af_t_E11B), (unsigned)_Alignof(af_t_E11B));
    fprintf(f, "NL RERS %zu %u\n", (size_t)sizeof(af_t_RERS), (unsigned)_Alignof(af_t_RERS));
    fprintf(f, "NO P8/E8S/E8A %zu\n", (size_t)offsetof(af_t_E8S, f_E8A));
    fprintf(f, "NO P8/E8S/E8B %zu\n", (size_t)offsetof(af_t_E8S, f_E8B));
    fprintf(f, "NO P9/E9F/E9A %zu\n", (size_t)offsetof(af_t_E9F, f_E9A));
    fprintf(f, "NO P9/E9F/E9B %zu\n", (size_t)offsetof(af_t_E9F, f_E9B));
    fprintf(f, "NO P10/E10D/E10A %zu\n", (size_t)offsetof(af_t_E10D, f_E10A));
    fprintf(f, "NO P10/E10D/E10B %zu\n", (size_t)offsetof(af_t_E10D, f_E10B));
    fprintf(f, "NO P11/E11B/E11A[0]/E11AE %zu\n", (size_t)offsetof(af_t_E11B, f_E11A[0]));
    fprintf(f, "NO P11/E11B/E11A[1]/E11AE %zu\n", (size_t)offsetof(af_t_E11B, f_E11A[1]));
    fprintf(f, "NO P11/E11B/E11D %zu\n", (size_t)offsetof(af_t_E11B, f_E11D));
    fprintf(f, "NO P11/E11B/E11I[0]/E11IE %zu\n", (size_t)offsetof(af_t_E11B, f_E11I[0]));
    fprintf(f, "NO P11/E11B/E11I[1]/E11IE %zu\n", (size_t)offsetof(af_t_E11B, f_E11I[1]));
    fprintf(f, "NO RET/RERS/RR0 %zu\n", (size_t)offsetof(af_t_RERS, f_RR0));
    fprintf(f, "NO RET/RERS/RRF %zu\n", (size_t)offsetof(af_t_RERS, f_RRF));
    fprintf(f, "NO RET/RERS/RRI %zu\n", (size_t)offsetof(af_t_RERS, f_RRI));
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
    af_r.f_RR0 = (uint64_t)((p_P0) + (p_P1));
    af_r.f_RRF = (float)((p_P9.f_E9A) + (1));
    af_r.f_RRI = (int32_t)((p_P8.f_E8A) + (p_P8.f_E8B));
    return af_r;
}
