/* AUTO-GENERATED native unit for case fixed-08-zero-param-scalar. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}


af_R_t af_native_fn(void) {
    af_R_t af_r;
    { uint64_t af_cb = 0x0000000012345678ULL; memcpy(&(af_r), &af_cb, 4); }
    return af_r;
}
