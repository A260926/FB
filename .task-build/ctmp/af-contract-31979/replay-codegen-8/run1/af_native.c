/* AUTO-GENERATED native unit for case fixed-04-mixed-nested. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL iMIX %zu %u\n", (size_t)sizeof(af_t_iMIX), (unsigned)_Alignof(af_t_iMIX));
    fprintf(f, "NL iINNER %zu %u\n", (size_t)sizeof(af_t_iINNER), (unsigned)_Alignof(af_t_iINNER));
    fprintf(f, "NL rMIX %zu %u\n", (size_t)sizeof(af_t_rMIX), (unsigned)_Alignof(af_t_rMIX));
    fprintf(f, "NL rINNER %zu %u\n", (size_t)sizeof(af_t_rINNER), (unsigned)_Alignof(af_t_rINNER));
    fprintf(f, "NO P0/iMIX/iM8 %zu\n", (size_t)offsetof(af_t_iMIX, f_iM8));
    fprintf(f, "NO P0/iMIX/iM16 %zu\n", (size_t)offsetof(af_t_iMIX, f_iM16));
    fprintf(f, "NO P0/iMIX/iM32 %zu\n", (size_t)offsetof(af_t_iMIX, f_iM32));
    fprintf(f, "NO P0/iMIX/iMF %zu\n", (size_t)offsetof(af_t_iMIX, f_iMF));
    fprintf(f, "NO P0/iMIX/iINNER/iNI %zu\n", (size_t)offsetof(af_t_iMIX, f_iINNER.f_iNI));
    fprintf(f, "NO P0/iMIX/iINNER/iNF %zu\n", (size_t)offsetof(af_t_iMIX, f_iINNER.f_iNF));
    fprintf(f, "NO P0/iMIX/iM64 %zu\n", (size_t)offsetof(af_t_iMIX, f_iM64));
    fprintf(f, "NO P0/iMIX/iMD %zu\n", (size_t)offsetof(af_t_iMIX, f_iMD));
    fprintf(f, "NO P0/iMIX/iMA[0]/iMAE %zu\n", (size_t)offsetof(af_t_iMIX, f_iMA[0]));
    fprintf(f, "NO P0/iMIX/iMA[1]/iMAE %zu\n", (size_t)offsetof(af_t_iMIX, f_iMA[1]));
    fprintf(f, "NO P0/iMIX/iMB %zu\n", (size_t)offsetof(af_t_iMIX, f_iMB));
    fprintf(f, "NO RET/rMIX/rM8 %zu\n", (size_t)offsetof(af_t_rMIX, f_rM8));
    fprintf(f, "NO RET/rMIX/rM16 %zu\n", (size_t)offsetof(af_t_rMIX, f_rM16));
    fprintf(f, "NO RET/rMIX/rM32 %zu\n", (size_t)offsetof(af_t_rMIX, f_rM32));
    fprintf(f, "NO RET/rMIX/rMF %zu\n", (size_t)offsetof(af_t_rMIX, f_rMF));
    fprintf(f, "NO RET/rMIX/rINNER/rNI %zu\n", (size_t)offsetof(af_t_rMIX, f_rINNER.f_rNI));
    fprintf(f, "NO RET/rMIX/rINNER/rNF %zu\n", (size_t)offsetof(af_t_rMIX, f_rINNER.f_rNF));
    fprintf(f, "NO RET/rMIX/rM64 %zu\n", (size_t)offsetof(af_t_rMIX, f_rM64));
    fprintf(f, "NO RET/rMIX/rMD %zu\n", (size_t)offsetof(af_t_rMIX, f_rMD));
    fprintf(f, "NO RET/rMIX/rMA[0]/rMAE %zu\n", (size_t)offsetof(af_t_rMIX, f_rMA[0]));
    fprintf(f, "NO RET/rMIX/rMA[1]/rMAE %zu\n", (size_t)offsetof(af_t_rMIX, f_rMA[1]));
    fprintf(f, "NO RET/rMIX/rMB %zu\n", (size_t)offsetof(af_t_rMIX, f_rMB));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_R_t af_r;
    af_r.f_rM8 = (int8_t)(p_P0.f_iM8);
    af_r.f_rM16 = (uint16_t)(p_P0.f_iM16);
    af_r.f_rM32 = (int32_t)(p_P0.f_iM32);
    af_r.f_rMF = (float)(p_P0.f_iMF);
    af_r.f_rINNER.f_rNI = (int32_t)(p_P0.f_iINNER.f_iNI);
    af_r.f_rINNER.f_rNF = (float)((p_P0.f_iINNER.f_iNF) + (1));
    af_r.f_rM64 = (uint64_t)(p_P1);
    af_r.f_rMD = (double)(p_P0.f_iMD);
    af_r.f_rMA[0] = (uint16_t)(p_P0.f_iMA[0]);
    af_r.f_rMA[1] = (uint16_t)(p_P0.f_iMA[1]);
    af_r.f_rMB = (int8_t)((p_P0.f_iMB) + (1));
    return af_r;
}
