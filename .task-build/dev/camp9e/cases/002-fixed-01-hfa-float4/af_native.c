/* AUTO-GENERATED native unit for case fixed-01-hfa-float4. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL HF4 %zu %u\n", (size_t)sizeof(af_t_HF4), (unsigned)_Alignof(af_t_HF4));
    fprintf(f, "NL RHF4 %zu %u\n", (size_t)sizeof(af_t_RHF4), (unsigned)_Alignof(af_t_RHF4));
    fprintf(f, "NO P0/HF4/H0 %zu\n", (size_t)offsetof(af_t_HF4, f_H0));
    fprintf(f, "NO P0/HF4/H1 %zu\n", (size_t)offsetof(af_t_HF4, f_H1));
    fprintf(f, "NO P0/HF4/H2 %zu\n", (size_t)offsetof(af_t_HF4, f_H2));
    fprintf(f, "NO P0/HF4/H3 %zu\n", (size_t)offsetof(af_t_HF4, f_H3));
    fprintf(f, "NO RET/RHF4/RH0 %zu\n", (size_t)offsetof(af_t_RHF4, f_RH0));
    fprintf(f, "NO RET/RHF4/RH1 %zu\n", (size_t)offsetof(af_t_RHF4, f_RH1));
    fprintf(f, "NO RET/RHF4/RH2 %zu\n", (size_t)offsetof(af_t_RHF4, f_RH2));
    fprintf(f, "NO RET/RHF4/RH3 %zu\n", (size_t)offsetof(af_t_RHF4, f_RH3));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_RH0 = (float)((p_P0.f_H0) + (1));
    af_r.f_RH1 = (float)((p_P0.f_H1) + (2));
    af_r.f_RH2 = (float)((p_P0.f_H2) + (3));
    af_r.f_RH3 = (float)((p_P0.f_H3) + (4));
    return af_r;
}
