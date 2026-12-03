/* AUTO-GENERATED native unit for case r777-022. */
#include "af_types.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Layout facts come solely from the C compiler:
 * sizeof, _Alignof and offsetof.  libffi offsets are computed
 * separately by the worker and compared by the oracle. */
void af_native_dump_layout(FILE *f) {
    fprintf(f, "AFNATIVE_LAYOUT_BEGIN\n");
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S12 %zu %u\n", (size_t)sizeof(af_t_S12), (unsigned)_Alignof(af_t_S12));
    fprintf(f, "NL S5 %zu %u\n", (size_t)sizeof(af_t_S5), (unsigned)_Alignof(af_t_S5));
    fprintf(f, "NL S11 %zu %u\n", (size_t)sizeof(af_t_S11), (unsigned)_Alignof(af_t_S11));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S21 %zu %u\n", (size_t)sizeof(af_t_S21), (unsigned)_Alignof(af_t_S21));
    fprintf(f, "NL S25 %zu %u\n", (size_t)sizeof(af_t_S25), (unsigned)_Alignof(af_t_S25));
    fprintf(f, "NL S31 %zu %u\n", (size_t)sizeof(af_t_S31), (unsigned)_Alignof(af_t_S31));
    fprintf(f, "NL S50 %zu %u\n", (size_t)sizeof(af_t_S50), (unsigned)_Alignof(af_t_S50));
    fprintf(f, "NL S49 %zu %u\n", (size_t)sizeof(af_t_S49), (unsigned)_Alignof(af_t_S49));
    fprintf(f, "NL S41 %zu %u\n", (size_t)sizeof(af_t_S41), (unsigned)_Alignof(af_t_S41));
    fprintf(f, "NL S48 %zu %u\n", (size_t)sizeof(af_t_S48), (unsigned)_Alignof(af_t_S48));
    fprintf(f, "NL S69 %zu %u\n", (size_t)sizeof(af_t_S69), (unsigned)_Alignof(af_t_S69));
    fprintf(f, "NL S67 %zu %u\n", (size_t)sizeof(af_t_S67), (unsigned)_Alignof(af_t_S67));
    fprintf(f, "NL S64 %zu %u\n", (size_t)sizeof(af_t_S64), (unsigned)_Alignof(af_t_S64));
    fprintf(f, "NL S71 %zu %u\n", (size_t)sizeof(af_t_S71), (unsigned)_Alignof(af_t_S71));
    fprintf(f, "NL S82 %zu %u\n", (size_t)sizeof(af_t_S82), (unsigned)_Alignof(af_t_S82));
    fprintf(f, "NO P1/S18/S12/S5/A2[0]/L1 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_S5.f_A2[0]));
    fprintf(f, "NO P1/S18/S12/S5/A2[1]/L1 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_S5.f_A2[1]));
    fprintf(f, "NO P1/S18/S12/S5/A2[2]/L1 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_S5.f_A2[2]));
    fprintf(f, "NO P1/S18/S12/S5/L3 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_S5.f_L3));
    fprintf(f, "NO P1/S18/S12/S5/L4 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_S5.f_L4));
    fprintf(f, "NO P1/S18/S12/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_A7[0]));
    fprintf(f, "NO P1/S18/S12/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_A7[1]));
    fprintf(f, "NO P1/S18/S12/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_A7[2]));
    fprintf(f, "NO P1/S18/S12/L8 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_L8));
    fprintf(f, "NO P1/S18/S12/S11/A10[0]/L9 %zu\n", (size_t)offsetof(af_t_S18, f_S12.f_S11.f_A10[0]));
    fprintf(f, "NO P1/S18/L13 %zu\n", (size_t)offsetof(af_t_S18, f_L13));
    fprintf(f, "NO P1/S18/A17[0]/S16/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0].f_L14));
    fprintf(f, "NO P1/S18/A17[0]/S16/L15 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0].f_L15));
    fprintf(f, "NO P1/S18/A17[1]/S16/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A17[1].f_L14));
    fprintf(f, "NO P1/S18/A17[1]/S16/L15 %zu\n", (size_t)offsetof(af_t_S18, f_A17[1].f_L15));
    fprintf(f, "NO P1/S18/A17[2]/S16/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A17[2].f_L14));
    fprintf(f, "NO P1/S18/A17[2]/S16/L15 %zu\n", (size_t)offsetof(af_t_S18, f_A17[2].f_L15));
    fprintf(f, "NO P1/S18/A17[3]/S16/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A17[3].f_L14));
    fprintf(f, "NO P1/S18/A17[3]/S16/L15 %zu\n", (size_t)offsetof(af_t_S18, f_A17[3].f_L15));
    fprintf(f, "NO P3/S21/L20 %zu\n", (size_t)offsetof(af_t_S21, f_L20));
    fprintf(f, "NO P4/S25/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S25, f_A23[0]));
    fprintf(f, "NO P4/S25/A23[1]/L22 %zu\n", (size_t)offsetof(af_t_S25, f_A23[1]));
    fprintf(f, "NO P4/S25/L24 %zu\n", (size_t)offsetof(af_t_S25, f_L24));
    fprintf(f, "NO P5/S31/L26 %zu\n", (size_t)offsetof(af_t_S31, f_L26));
    fprintf(f, "NO P5/S31/L27 %zu\n", (size_t)offsetof(af_t_S31, f_L27));
    fprintf(f, "NO P5/S31/L28 %zu\n", (size_t)offsetof(af_t_S31, f_L28));
    fprintf(f, "NO P5/S31/L29 %zu\n", (size_t)offsetof(af_t_S31, f_L29));
    fprintf(f, "NO P5/S31/L30 %zu\n", (size_t)offsetof(af_t_S31, f_L30));
    fprintf(f, "NO P6/S50/S49/L32 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_L32));
    fprintf(f, "NO P6/S50/S49/S41/A34[0]/L33 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S41.f_A34[0]));
    fprintf(f, "NO P6/S50/S49/S41/A34[1]/L33 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S41.f_A34[1]));
    fprintf(f, "NO P6/S50/S49/S41/A34[2]/L33 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S41.f_A34[2]));
    fprintf(f, "NO P6/S50/S49/S41/L35 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S41.f_L35));
    fprintf(f, "NO P6/S50/S49/S41/L36 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S41.f_L36));
    fprintf(f, "NO P6/S50/S49/S41/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S41.f_A38[0]));
    fprintf(f, "NO P6/S50/S49/S41/A40[0]/L39 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S41.f_A40[0]));
    fprintf(f, "NO P6/S50/S49/L42 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_L42));
    fprintf(f, "NO P6/S50/S49/S48/A44[0]/L43 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S48.f_A44[0]));
    fprintf(f, "NO P6/S50/S49/S48/A44[1]/L43 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S48.f_A44[1]));
    fprintf(f, "NO P6/S50/S49/S48/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S48.f_A46[0]));
    fprintf(f, "NO P6/S50/S49/S48/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S48.f_A46[1]));
    fprintf(f, "NO P6/S50/S49/S48/A46[2]/L45 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S48.f_A46[2]));
    fprintf(f, "NO P6/S50/S49/S48/L47 %zu\n", (size_t)offsetof(af_t_S50, f_S49.f_S48.f_L47));
    fprintf(f, "NO P7/S69/A52[0]/L51 %zu\n", (size_t)offsetof(af_t_S69, f_A52[0]));
    fprintf(f, "NO P7/S69/A52[1]/L51 %zu\n", (size_t)offsetof(af_t_S69, f_A52[1]));
    fprintf(f, "NO P7/S69/L53 %zu\n", (size_t)offsetof(af_t_S69, f_L53));
    fprintf(f, "NO P7/S69/S67/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_A55[0]));
    fprintf(f, "NO P7/S69/S67/S64/L56 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_L56));
    fprintf(f, "NO P7/S69/S67/S64/L57 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_L57));
    fprintf(f, "NO P7/S69/S67/S64/A59[0]/L58 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A59[0]));
    fprintf(f, "NO P7/S69/S67/S64/A59[1]/L58 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A59[1]));
    fprintf(f, "NO P7/S69/S67/S64/A59[2]/L58 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A59[2]));
    fprintf(f, "NO P7/S69/S67/S64/A59[3]/L58 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A59[3]));
    fprintf(f, "NO P7/S69/S67/S64/A61[0]/L60 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A61[0]));
    fprintf(f, "NO P7/S69/S67/S64/A63[0]/L62 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A63[0]));
    fprintf(f, "NO P7/S69/S67/S64/A63[1]/L62 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A63[1]));
    fprintf(f, "NO P7/S69/S67/S64/A63[2]/L62 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A63[2]));
    fprintf(f, "NO P7/S69/S67/S64/A63[3]/L62 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_S64.f_A63[3]));
    fprintf(f, "NO P7/S69/S67/A66[0]/L65 %zu\n", (size_t)offsetof(af_t_S69, f_S67.f_A66[0]));
    fprintf(f, "NO P7/S69/L68 %zu\n", (size_t)offsetof(af_t_S69, f_L68));
    fprintf(f, "NO P8/S71/L70 %zu\n", (size_t)offsetof(af_t_S71, f_L70));
    fprintf(f, "NO RET/S82/A73[0]/L72 %zu\n", (size_t)offsetof(af_t_S82, f_A73[0]));
    fprintf(f, "NO RET/S82/A73[1]/L72 %zu\n", (size_t)offsetof(af_t_S82, f_A73[1]));
    fprintf(f, "NO RET/S82/A73[2]/L72 %zu\n", (size_t)offsetof(af_t_S82, f_A73[2]));
    fprintf(f, "NO RET/S82/A75[0]/L74 %zu\n", (size_t)offsetof(af_t_S82, f_A75[0]));
    fprintf(f, "NO RET/S82/A75[1]/L74 %zu\n", (size_t)offsetof(af_t_S82, f_A75[1]));
    fprintf(f, "NO RET/S82/A75[2]/L74 %zu\n", (size_t)offsetof(af_t_S82, f_A75[2]));
    fprintf(f, "NO RET/S82/L76 %zu\n", (size_t)offsetof(af_t_S82, f_L76));
    fprintf(f, "NO RET/S82/L77 %zu\n", (size_t)offsetof(af_t_S82, f_L77));
    fprintf(f, "NO RET/S82/A79[0]/L78 %zu\n", (size_t)offsetof(af_t_S82, f_A79[0]));
    fprintf(f, "NO RET/S82/A79[1]/L78 %zu\n", (size_t)offsetof(af_t_S82, f_A79[1]));
    fprintf(f, "NO RET/S82/A79[2]/L78 %zu\n", (size_t)offsetof(af_t_S82, f_A79[2]));
    fprintf(f, "NO RET/S82/A81[0]/L80 %zu\n", (size_t)offsetof(af_t_S82, f_A81[0]));
    fprintf(f, "NO RET/S82/A81[1]/L80 %zu\n", (size_t)offsetof(af_t_S82, f_A81[1]));
    fprintf(f, "NO RET/S82/A81[2]/L80 %zu\n", (size_t)offsetof(af_t_S82, f_A81[2]));
    fprintf(f, "NO RET/S82/A81[3]/L80 %zu\n", (size_t)offsetof(af_t_S82, f_A81[3]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;
af_arg_P5_t af_obs_P5;
af_arg_P6_t af_obs_P6;
af_arg_P7_t af_obs_P7;
af_arg_P8_t af_obs_P8;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_obs_P5 = p_P5;
    af_obs_P6 = p_P6;
    af_obs_P7 = p_P7;
    af_obs_P8 = p_P8;
    af_R_t af_r;
    af_r.f_A73[0] = (uint64_t)((p_P7.f_S67.f_S64.f_A61[0]) + (p_P5.f_L30));
    af_r.f_A73[1] = (uint64_t)((p_P7.f_S67.f_S64.f_A59[0]) + (2));
    af_r.f_A73[2] = (uint64_t)((p_P7.f_L68) + (1));
    af_r.f_A75[0] = (double)((p_P7.f_S67.f_A55[0]) + (p_P7.f_S67.f_A55[0]));
    af_r.f_A75[1] = (double)(p_P1.f_S12.f_S11.f_A10[0]);
    af_r.f_A75[2] = (double)(p_P7.f_S67.f_S64.f_A59[0]);
    af_r.f_L76 = (uint64_t)((p_P6.f_S49.f_S48.f_A44[1]) + (3));
    af_r.f_L77 = (double)(p_P3.f_L20);
    af_r.f_A79[0] = (float)((p_P1.f_A17[1].f_L14) + (2));
    af_r.f_A79[1] = (float)((p_P6.f_S49.f_L42) + (2));
    af_r.f_A79[2] = (float)((p_P3.f_L20) + (1));
    af_r.f_A81[0] = (int32_t)(p_P0);
    af_r.f_A81[1] = (int32_t)((p_P4.f_A23[0]) + (1));
    af_r.f_A81[2] = (int32_t)((p_P6.f_S49.f_S48.f_A46[0]) + (p_P6.f_S49.f_S41.f_A34[0]));
    af_r.f_A81[3] = (int32_t)((p_P1.f_S12.f_A7[1]) + (p_P7.f_S67.f_S64.f_A63[0]));
    return af_r;
}
