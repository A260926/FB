/* AUTO-GENERATED native unit for case r3016-010. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NO RET/S10/A1[0]/L0 %zu\n", (size_t)offsetof(af_t_S10, f_A1[0]));
    fprintf(f, "NO RET/S10/A1[1]/L0 %zu\n", (size_t)offsetof(af_t_S10, f_A1[1]));
    fprintf(f, "NO RET/S10/A1[2]/L0 %zu\n", (size_t)offsetof(af_t_S10, f_A1[2]));
    fprintf(f, "NO RET/S10/A1[3]/L0 %zu\n", (size_t)offsetof(af_t_S10, f_A1[3]));
    fprintf(f, "NO RET/S10/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S10, f_A3[0]));
    fprintf(f, "NO RET/S10/A3[1]/L2 %zu\n", (size_t)offsetof(af_t_S10, f_A3[1]));
    fprintf(f, "NO RET/S10/A3[2]/L2 %zu\n", (size_t)offsetof(af_t_S10, f_A3[2]));
    fprintf(f, "NO RET/S10/L4 %zu\n", (size_t)offsetof(af_t_S10, f_L4));
    fprintf(f, "NO RET/S10/L5 %zu\n", (size_t)offsetof(af_t_S10, f_L5));
    fprintf(f, "NO RET/S10/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S10, f_A7[0]));
    fprintf(f, "NO RET/S10/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S10, f_A7[1]));
    fprintf(f, "NO RET/S10/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S10, f_A7[2]));
    fprintf(f, "NO RET/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S10, f_A9[0]));
    fprintf(f, "NO RET/S10/A9[1]/L8 %zu\n", (size_t)offsetof(af_t_S10, f_A9[1]));
    fprintf(f, "NO RET/S10/A9[2]/L8 %zu\n", (size_t)offsetof(af_t_S10, f_A9[2]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}


af_R_t af_native_fn(void) {
    af_R_t af_r;
    { uint64_t af_cb = 0x0000000000000007ULL; memcpy(&(af_r).f_A1[0], &af_cb, 8); }
    { uint64_t af_cb = 0x0000000000000001ULL; memcpy(&(af_r).f_A1[1], &af_cb, 8); }
    { uint64_t af_cb = 0x0000000000000007ULL; memcpy(&(af_r).f_A1[2], &af_cb, 8); }
    { uint64_t af_cb = 0x0000000000000003ULL; memcpy(&(af_r).f_A1[3], &af_cb, 8); }
    { uint64_t af_cb = 0x4030000000000000ULL; memcpy(&(af_r).f_A3[0], &af_cb, 8); }
    { uint64_t af_cb = 0x4008000000000000ULL; memcpy(&(af_r).f_A3[1], &af_cb, 8); }
    { uint64_t af_cb = 0x3ff0000000000000ULL; memcpy(&(af_r).f_A3[2], &af_cb, 8); }
    { uint64_t af_cb = 0x0000000000000001ULL; memcpy(&(af_r).f_L4, &af_cb, 8); }
    { uint64_t af_cb = 0x4030000000000000ULL; memcpy(&(af_r).f_L5, &af_cb, 8); }
    { uint64_t af_cb = 0x0000000040800000ULL; memcpy(&(af_r).f_A7[0], &af_cb, 4); }
    { uint64_t af_cb = 0x000000003f000000ULL; memcpy(&(af_r).f_A7[1], &af_cb, 4); }
    { uint64_t af_cb = 0x000000003f000000ULL; memcpy(&(af_r).f_A7[2], &af_cb, 4); }
    { uint64_t af_cb = 0x0000000000000002ULL; memcpy(&(af_r).f_A9[0], &af_cb, 4); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A9[1], &af_cb, 4); }
    { uint64_t af_cb = 0x0000000000000000ULL; memcpy(&(af_r).f_A9[2], &af_cb, 4); }
    return af_r;
}
