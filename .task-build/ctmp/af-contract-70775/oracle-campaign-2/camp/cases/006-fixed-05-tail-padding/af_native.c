/* AUTO-GENERATED native unit for case fixed-05-tail-padding. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL TAIL %zu %u\n", (size_t)sizeof(af_t_TAIL), (unsigned)_Alignof(af_t_TAIL));
    fprintf(f, "NL TIN %zu %u\n", (size_t)sizeof(af_t_TIN), (unsigned)_Alignof(af_t_TIN));
    fprintf(f, "NL RTAIL %zu %u\n", (size_t)sizeof(af_t_RTAIL), (unsigned)_Alignof(af_t_RTAIL));
    fprintf(f, "NL RTIN %zu %u\n", (size_t)sizeof(af_t_RTIN), (unsigned)_Alignof(af_t_RTIN));
    fprintf(f, "NO P0/TAIL/TC %zu\n", (size_t)offsetof(af_t_TAIL, f_TC));
    fprintf(f, "NO P0/TAIL/TIN/TPU %zu\n", (size_t)offsetof(af_t_TAIL, f_TIN.f_TPU));
    fprintf(f, "NO P0/TAIL/TD %zu\n", (size_t)offsetof(af_t_TAIL, f_TD));
    fprintf(f, "NO RET/RTAIL/RTC %zu\n", (size_t)offsetof(af_t_RTAIL, f_RTC));
    fprintf(f, "NO RET/RTAIL/RTIN/RTPU %zu\n", (size_t)offsetof(af_t_RTAIL, f_RTIN.f_RTPU));
    fprintf(f, "NO RET/RTAIL/RTD %zu\n", (size_t)offsetof(af_t_RTAIL, f_RTD));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_RTC = (int8_t)(p_P0.f_TC);
    af_r.f_RTIN.f_RTPU = (uint64_t)(p_P0.f_TIN.f_TPU);
    af_r.f_RTD = (int8_t)(p_P0.f_TD);
    return af_r;
}
