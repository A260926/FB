/* AUTO-GENERATED native unit for case fixed-07-big-return. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL BSMALL %zu %u\n", (size_t)sizeof(af_t_BSMALL), (unsigned)_Alignof(af_t_BSMALL));
    fprintf(f, "NL RBIG %zu %u\n", (size_t)sizeof(af_t_RBIG), (unsigned)_Alignof(af_t_RBIG));
    fprintf(f, "NO P1/BSMALL/SF0 %zu\n", (size_t)offsetof(af_t_BSMALL, f_SF0));
    fprintf(f, "NO P1/BSMALL/SF1 %zu\n", (size_t)offsetof(af_t_BSMALL, f_SF1));
    fprintf(f, "NO RET/RBIG/RB0 %zu\n", (size_t)offsetof(af_t_RBIG, f_RB0));
    fprintf(f, "NO RET/RBIG/RB1 %zu\n", (size_t)offsetof(af_t_RBIG, f_RB1));
    fprintf(f, "NO RET/RBIG/RB2 %zu\n", (size_t)offsetof(af_t_RBIG, f_RB2));
    fprintf(f, "NO RET/RBIG/RB3 %zu\n", (size_t)offsetof(af_t_RBIG, f_RB3));
    fprintf(f, "NO RET/RBIG/RB4 %zu\n", (size_t)offsetof(af_t_RBIG, f_RB4));
    fprintf(f, "NO RET/RBIG/RD0 %zu\n", (size_t)offsetof(af_t_RBIG, f_RD0));
    fprintf(f, "NO RET/RBIG/RD1 %zu\n", (size_t)offsetof(af_t_RBIG, f_RD1));
    fprintf(f, "NO RET/RBIG/RD2 %zu\n", (size_t)offsetof(af_t_RBIG, f_RD2));
    fprintf(f, "NO RET/RBIG/RF0 %zu\n", (size_t)offsetof(af_t_RBIG, f_RF0));
    fprintf(f, "NO RET/RBIG/RF1 %zu\n", (size_t)offsetof(af_t_RBIG, f_RF1));
    fprintf(f, "NO RET/RBIG/RF2 %zu\n", (size_t)offsetof(af_t_RBIG, f_RF2));
    fprintf(f, "NO RET/RBIG/RF3 %zu\n", (size_t)offsetof(af_t_RBIG, f_RF3));
    fprintf(f, "NO RET/RBIG/RI0 %zu\n", (size_t)offsetof(af_t_RBIG, f_RI0));
    fprintf(f, "NO RET/RBIG/RI1 %zu\n", (size_t)offsetof(af_t_RBIG, f_RI1));
    fprintf(f, "NO RET/RBIG/RI2 %zu\n", (size_t)offsetof(af_t_RBIG, f_RI2));
    fprintf(f, "NO RET/RBIG/RI3 %zu\n", (size_t)offsetof(af_t_RBIG, f_RI3));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_RB0 = (uint64_t)(p_P0);
    af_r.f_RB1 = (uint64_t)((p_P0) + (1));
    af_r.f_RB2 = (uint64_t)(p_P0);
    af_r.f_RB3 = (uint64_t)((p_P0) + (p_P0));
    af_r.f_RB4 = (uint64_t)(p_P0);
    af_r.f_RD0 = (double)(p_P1.f_SF0);
    af_r.f_RD1 = (double)((p_P1.f_SF1) + (1));
    af_r.f_RD2 = (double)(p_P1.f_SF1);
    af_r.f_RF0 = (float)(p_P1.f_SF0);
    af_r.f_RF1 = (float)((p_P1.f_SF0) + (2));
    af_r.f_RF2 = (float)(p_P1.f_SF1);
    af_r.f_RF3 = (float)((p_P1.f_SF0) + (p_P1.f_SF1));
    af_r.f_RI0 = (int32_t)(p_P0);
    af_r.f_RI1 = (int32_t)(p_P0);
    af_r.f_RI2 = (int32_t)(p_P0);
    af_r.f_RI3 = (int32_t)(p_P0);
    return af_r;
}
