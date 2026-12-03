/* AUTO-GENERATED native unit for case fixed-02-hfa-double2. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL HD2 %zu %u\n", (size_t)sizeof(af_t_HD2), (unsigned)_Alignof(af_t_HD2));
    fprintf(f, "NL RHD2 %zu %u\n", (size_t)sizeof(af_t_RHD2), (unsigned)_Alignof(af_t_RHD2));
    fprintf(f, "NO P0/HD2/D0 %zu\n", (size_t)offsetof(af_t_HD2, f_D0));
    fprintf(f, "NO P0/HD2/D1 %zu\n", (size_t)offsetof(af_t_HD2, f_D1));
    fprintf(f, "NO RET/RHD2/RD0 %zu\n", (size_t)offsetof(af_t_RHD2, f_RD0));
    fprintf(f, "NO RET/RHD2/RD1 %zu\n", (size_t)offsetof(af_t_RHD2, f_RD1));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_RD0 = (double)((p_P0.f_D0) + (1));
    af_r.f_RD1 = (double)((p_P0.f_D1) + (p_P1));
    return af_r;
}
