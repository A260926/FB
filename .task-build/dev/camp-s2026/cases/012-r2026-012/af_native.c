/* AUTO-GENERATED native unit for case r2026-012. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S9 %zu %u\n", (size_t)sizeof(af_t_S9), (unsigned)_Alignof(af_t_S9));
    fprintf(f, "NO RET/S9/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S9, f_A1[0]));
    fprintf(f, "NO RET/S9/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S9, f_A1[1]));
    fprintf(f, "NO RET/S9/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S9, f_A3[0]));
    fprintf(f, "NO RET/S9/L4 %zu\n", (size_t)offsetof(af_t_S9, f_L4));
    fprintf(f, "NO RET/S9/A6[0]/L5 %zu\n", (size_t)offsetof(af_t_S9, f_A6[0]));
    fprintf(f, "NO RET/S9/A6[1]/L5 %zu\n", (size_t)offsetof(af_t_S9, f_A6[1]));
    fprintf(f, "NO RET/S9/A6[2]/L5 %zu\n", (size_t)offsetof(af_t_S9, f_A6[2]));
    fprintf(f, "NO RET/S9/A8[0]/L7 %zu\n", (size_t)offsetof(af_t_S9, f_A8[0]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}


af_R_t af_native_fn(void) {
    af_R_t af_r;
    { uint64_t af_cb = 0x0000000000000003ULL; memcpy(&(af_r).f_A1[0], &af_cb, 1); }
    { uint64_t af_cb = 0x0000000000000008ULL; memcpy(&(af_r).f_A1[1], &af_cb, 1); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A3[0], &af_cb, 2); }
    { uint64_t af_cb = 0x0000000040000000ULL; memcpy(&(af_r).f_L4, &af_cb, 4); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A6[0], &af_cb, 2); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A6[1], &af_cb, 2); }
    { uint64_t af_cb = 0x0000000000000000ULL; memcpy(&(af_r).f_A6[2], &af_cb, 2); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A8[0], &af_cb, 2); }
    return af_r;
}
