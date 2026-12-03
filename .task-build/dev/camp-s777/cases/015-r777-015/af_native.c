/* AUTO-GENERATED native unit for case r777-015. */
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
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r = (uint16_t)((p_P1) + (3));
    return af_r;
}
