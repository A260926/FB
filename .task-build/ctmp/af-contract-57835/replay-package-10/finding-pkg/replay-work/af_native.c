/* AUTO-GENERATED native unit for case fixed-00-base-b. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL BB %zu %u\n", (size_t)sizeof(af_t_BB), (unsigned)_Alignof(af_t_BB));
    fprintf(f, "NL BA %zu %u\n", (size_t)sizeof(af_t_BA), (unsigned)_Alignof(af_t_BA));
    fprintf(f, "NL RBB %zu %u\n", (size_t)sizeof(af_t_RBB), (unsigned)_Alignof(af_t_RBB));
    fprintf(f, "NL RBA %zu %u\n", (size_t)sizeof(af_t_RBA), (unsigned)_Alignof(af_t_RBA));
    fprintf(f, "NO P1/BB/BX %zu\n", (size_t)offsetof(af_t_BB, f_BX));
    fprintf(f, "NO P1/BB/BA/BA1 %zu\n", (size_t)offsetof(af_t_BB, f_BA.f_BA1));
    fprintf(f, "NO P1/BB/BA/BA2 %zu\n", (size_t)offsetof(af_t_BB, f_BA.f_BA2));
    fprintf(f, "NO RET/RBB/RBX %zu\n", (size_t)offsetof(af_t_RBB, f_RBX));
    fprintf(f, "NO RET/RBB/RBA/RBA1 %zu\n", (size_t)offsetof(af_t_RBB, f_RBA.f_RBA1));
    fprintf(f, "NO RET/RBB/RBA/RBA2 %zu\n", (size_t)offsetof(af_t_RBB, f_RBA.f_RBA2));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_RBX = (float)((p_P0) + (p_P1.f_BX));
    af_r.f_RBA.f_RBA1 = (float)((p_P0) + (p_P1.f_BA.f_BA1));
    af_r.f_RBA.f_RBA2 = (float)((p_P0) + (p_P1.f_BA.f_BA2));
    return af_r;
}
