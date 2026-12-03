/* AUTO-GENERATED native unit for case fixed-03-class-split. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL FF2 %zu %u\n", (size_t)sizeof(af_t_FF2), (unsigned)_Alignof(af_t_FF2));
    fprintf(f, "NL II2 %zu %u\n", (size_t)sizeof(af_t_II2), (unsigned)_Alignof(af_t_II2));
    fprintf(f, "NL RMX8 %zu %u\n", (size_t)sizeof(af_t_RMX8), (unsigned)_Alignof(af_t_RMX8));
    fprintf(f, "NO P0/FF2/FF0 %zu\n", (size_t)offsetof(af_t_FF2, f_FF0));
    fprintf(f, "NO P0/FF2/FF1 %zu\n", (size_t)offsetof(af_t_FF2, f_FF1));
    fprintf(f, "NO P1/II2/II0 %zu\n", (size_t)offsetof(af_t_II2, f_II0));
    fprintf(f, "NO P1/II2/II1 %zu\n", (size_t)offsetof(af_t_II2, f_II1));
    fprintf(f, "NO RET/RMX8/RMF %zu\n", (size_t)offsetof(af_t_RMX8, f_RMF));
    fprintf(f, "NO RET/RMX8/RMI %zu\n", (size_t)offsetof(af_t_RMX8, f_RMI));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_RMF = (float)((p_P0.f_FF0) + (p_P0.f_FF1));
    af_r.f_RMI = (int32_t)((p_P1.f_II0) + (p_P1.f_II1));
    return af_r;
}
