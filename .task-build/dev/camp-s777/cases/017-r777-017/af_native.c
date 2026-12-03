/* AUTO-GENERATED native unit for case r777-017. */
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
    fprintf(f, "NL S18 %zu %u\n", (size_t)sizeof(af_t_S18), (unsigned)_Alignof(af_t_S18));
    fprintf(f, "NL S10 %zu %u\n", (size_t)sizeof(af_t_S10), (unsigned)_Alignof(af_t_S10));
    fprintf(f, "NL S16 %zu %u\n", (size_t)sizeof(af_t_S16), (unsigned)_Alignof(af_t_S16));
    fprintf(f, "NL S33 %zu %u\n", (size_t)sizeof(af_t_S33), (unsigned)_Alignof(af_t_S33));
    fprintf(f, "NL S32 %zu %u\n", (size_t)sizeof(af_t_S32), (unsigned)_Alignof(af_t_S32));
    fprintf(f, "NL S27 %zu %u\n", (size_t)sizeof(af_t_S27), (unsigned)_Alignof(af_t_S27));
    fprintf(f, "NL S53 %zu %u\n", (size_t)sizeof(af_t_S53), (unsigned)_Alignof(af_t_S53));
    fprintf(f, "NL S44 %zu %u\n", (size_t)sizeof(af_t_S44), (unsigned)_Alignof(af_t_S44));
    fprintf(f, "NL S39 %zu %u\n", (size_t)sizeof(af_t_S39), (unsigned)_Alignof(af_t_S39));
    fprintf(f, "NL S49 %zu %u\n", (size_t)sizeof(af_t_S49), (unsigned)_Alignof(af_t_S49));
    fprintf(f, "NL S52 %zu %u\n", (size_t)sizeof(af_t_S52), (unsigned)_Alignof(af_t_S52));
    fprintf(f, "NL S64 %zu %u\n", (size_t)sizeof(af_t_S64), (unsigned)_Alignof(af_t_S64));
    fprintf(f, "NO P0/S1/L0 %zu\n", (size_t)offsetof(af_t_S1, f_L0));
    fprintf(f, "NO P1/S18/A11[0]/S10/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_A3[0]));
    fprintf(f, "NO P1/S18/A11[0]/S10/A3[1]/L2 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_A3[1]));
    fprintf(f, "NO P1/S18/A11[0]/S10/A3[2]/L2 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_A3[2]));
    fprintf(f, "NO P1/S18/A11[0]/S10/A3[3]/L2 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_A3[3]));
    fprintf(f, "NO P1/S18/A11[0]/S10/L4 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_L4));
    fprintf(f, "NO P1/S18/A11[0]/S10/L5 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_L5));
    fprintf(f, "NO P1/S18/A11[0]/S10/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_A7[0]));
    fprintf(f, "NO P1/S18/A11[0]/S10/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_A7[1]));
    fprintf(f, "NO P1/S18/A11[0]/S10/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_A7[2]));
    fprintf(f, "NO P1/S18/A11[0]/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A11[0].f_A9[0]));
    fprintf(f, "NO P1/S18/A11[1]/S10/A3[0]/L2 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_A3[0]));
    fprintf(f, "NO P1/S18/A11[1]/S10/A3[1]/L2 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_A3[1]));
    fprintf(f, "NO P1/S18/A11[1]/S10/A3[2]/L2 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_A3[2]));
    fprintf(f, "NO P1/S18/A11[1]/S10/A3[3]/L2 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_A3[3]));
    fprintf(f, "NO P1/S18/A11[1]/S10/L4 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_L4));
    fprintf(f, "NO P1/S18/A11[1]/S10/L5 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_L5));
    fprintf(f, "NO P1/S18/A11[1]/S10/A7[0]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_A7[0]));
    fprintf(f, "NO P1/S18/A11[1]/S10/A7[1]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_A7[1]));
    fprintf(f, "NO P1/S18/A11[1]/S10/A7[2]/L6 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_A7[2]));
    fprintf(f, "NO P1/S18/A11[1]/S10/A9[0]/L8 %zu\n", (size_t)offsetof(af_t_S18, f_A11[1].f_A9[0]));
    fprintf(f, "NO P1/S18/A17[0]/S16/L12 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0].f_L12));
    fprintf(f, "NO P1/S18/A17[0]/S16/L13 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0].f_L13));
    fprintf(f, "NO P1/S18/A17[0]/S16/A15[0]/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0].f_A15[0]));
    fprintf(f, "NO P1/S18/A17[0]/S16/A15[1]/L14 %zu\n", (size_t)offsetof(af_t_S18, f_A17[0].f_A15[1]));
    fprintf(f, "NO P3/S33/A21[0]/L20 %zu\n", (size_t)offsetof(af_t_S33, f_A21[0]));
    fprintf(f, "NO P3/S33/A21[1]/L20 %zu\n", (size_t)offsetof(af_t_S33, f_A21[1]));
    fprintf(f, "NO P3/S33/A23[0]/L22 %zu\n", (size_t)offsetof(af_t_S33, f_A23[0]));
    fprintf(f, "NO P3/S33/A23[1]/L22 %zu\n", (size_t)offsetof(af_t_S33, f_A23[1]));
    fprintf(f, "NO P3/S33/A23[2]/L22 %zu\n", (size_t)offsetof(af_t_S33, f_A23[2]));
    fprintf(f, "NO P3/S33/A23[3]/L22 %zu\n", (size_t)offsetof(af_t_S33, f_A23[3]));
    fprintf(f, "NO P3/S33/L24 %zu\n", (size_t)offsetof(af_t_S33, f_L24));
    fprintf(f, "NO P3/S33/L25 %zu\n", (size_t)offsetof(af_t_S33, f_L25));
    fprintf(f, "NO P3/S33/S32/S27/L26 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_S27.f_L26));
    fprintf(f, "NO P3/S33/S32/L28 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_L28));
    fprintf(f, "NO P3/S33/S32/L29 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_L29));
    fprintf(f, "NO P3/S33/S32/L30 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_L30));
    fprintf(f, "NO P3/S33/S32/L31 %zu\n", (size_t)offsetof(af_t_S33, f_S32.f_L31));
    fprintf(f, "NO P4/S53/L34 %zu\n", (size_t)offsetof(af_t_S53, f_L34));
    fprintf(f, "NO P4/S53/S44/S39/A36[0]/L35 %zu\n", (size_t)offsetof(af_t_S53, f_S44.f_S39.f_A36[0]));
    fprintf(f, "NO P4/S53/S44/S39/A36[1]/L35 %zu\n", (size_t)offsetof(af_t_S53, f_S44.f_S39.f_A36[1]));
    fprintf(f, "NO P4/S53/S44/S39/A38[0]/L37 %zu\n", (size_t)offsetof(af_t_S53, f_S44.f_S39.f_A38[0]));
    fprintf(f, "NO P4/S53/S44/L40 %zu\n", (size_t)offsetof(af_t_S53, f_S44.f_L40));
    fprintf(f, "NO P4/S53/S44/A42[0]/L41 %zu\n", (size_t)offsetof(af_t_S53, f_S44.f_A42[0]));
    fprintf(f, "NO P4/S53/S44/A42[1]/L41 %zu\n", (size_t)offsetof(af_t_S53, f_S44.f_A42[1]));
    fprintf(f, "NO P4/S53/S44/A42[2]/L41 %zu\n", (size_t)offsetof(af_t_S53, f_S44.f_A42[2]));
    fprintf(f, "NO P4/S53/S44/L43 %zu\n", (size_t)offsetof(af_t_S53, f_S44.f_L43));
    fprintf(f, "NO P4/S53/S49/A46[0]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S49.f_A46[0]));
    fprintf(f, "NO P4/S53/S49/A46[1]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S49.f_A46[1]));
    fprintf(f, "NO P4/S53/S49/A46[2]/L45 %zu\n", (size_t)offsetof(af_t_S53, f_S49.f_A46[2]));
    fprintf(f, "NO P4/S53/S49/L47 %zu\n", (size_t)offsetof(af_t_S53, f_S49.f_L47));
    fprintf(f, "NO P4/S53/S49/L48 %zu\n", (size_t)offsetof(af_t_S53, f_S49.f_L48));
    fprintf(f, "NO P4/S53/L50 %zu\n", (size_t)offsetof(af_t_S53, f_L50));
    fprintf(f, "NO P4/S53/S52/L51 %zu\n", (size_t)offsetof(af_t_S53, f_S52.f_L51));
    fprintf(f, "NO RET/S64/A55[0]/L54 %zu\n", (size_t)offsetof(af_t_S64, f_A55[0]));
    fprintf(f, "NO RET/S64/A55[1]/L54 %zu\n", (size_t)offsetof(af_t_S64, f_A55[1]));
    fprintf(f, "NO RET/S64/A55[2]/L54 %zu\n", (size_t)offsetof(af_t_S64, f_A55[2]));
    fprintf(f, "NO RET/S64/A55[3]/L54 %zu\n", (size_t)offsetof(af_t_S64, f_A55[3]));
    fprintf(f, "NO RET/S64/A57[0]/L56 %zu\n", (size_t)offsetof(af_t_S64, f_A57[0]));
    fprintf(f, "NO RET/S64/A57[1]/L56 %zu\n", (size_t)offsetof(af_t_S64, f_A57[1]));
    fprintf(f, "NO RET/S64/L58 %zu\n", (size_t)offsetof(af_t_S64, f_L58));
    fprintf(f, "NO RET/S64/L59 %zu\n", (size_t)offsetof(af_t_S64, f_L59));
    fprintf(f, "NO RET/S64/A61[0]/L60 %zu\n", (size_t)offsetof(af_t_S64, f_A61[0]));
    fprintf(f, "NO RET/S64/A61[1]/L60 %zu\n", (size_t)offsetof(af_t_S64, f_A61[1]));
    fprintf(f, "NO RET/S64/A61[2]/L60 %zu\n", (size_t)offsetof(af_t_S64, f_A61[2]));
    fprintf(f, "NO RET/S64/A61[3]/L60 %zu\n", (size_t)offsetof(af_t_S64, f_A61[3]));
    fprintf(f, "NO RET/S64/A63[0]/L62 %zu\n", (size_t)offsetof(af_t_S64, f_A63[0]));
    fprintf(f, "NO RET/S64/A63[1]/L62 %zu\n", (size_t)offsetof(af_t_S64, f_A63[1]));
    fprintf(f, "NO RET/S64/A63[2]/L62 %zu\n", (size_t)offsetof(af_t_S64, f_A63[2]));
    fprintf(f, "NO RET/S64/A63[3]/L62 %zu\n", (size_t)offsetof(af_t_S64, f_A63[3]));
    fprintf(f, "AFNATIVE_LAYOUT_END\n");
}

af_arg_P0_t af_obs_P0;
af_arg_P1_t af_obs_P1;
af_arg_P2_t af_obs_P2;
af_arg_P3_t af_obs_P3;
af_arg_P4_t af_obs_P4;

af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4) {
    af_obs_P0 = p_P0;
    af_obs_P1 = p_P1;
    af_obs_P2 = p_P2;
    af_obs_P3 = p_P3;
    af_obs_P4 = p_P4;
    af_R_t af_r;
    af_r.f_A55[0] = (uint64_t)((p_P3.f_A23[1]) + (2));
    af_r.f_A55[1] = (uint64_t)(p_P1.f_A11[0].f_L4);
    af_r.f_A55[2] = (uint64_t)((p_P4.f_S44.f_S39.f_A38[0]) + (p_P4.f_S44.f_S39.f_A38[0]));
    af_r.f_A55[3] = (uint64_t)((p_P1.f_A17[0].f_L13) + (2));
    af_r.f_A57[0] = (double)(p_P1.f_A17[0].f_L13);
    af_r.f_A57[1] = (double)((p_P4.f_S44.f_S39.f_A36[0]) + (1));
    af_r.f_L58 = (uint64_t)((p_P3.f_S32.f_S27.f_L26) + (1));
    af_r.f_L59 = (double)(p_P3.f_A23[3]);
    af_r.f_A61[0] = (float)((p_P4.f_S44.f_A42[1]) + (3));
    af_r.f_A61[1] = (float)((p_P1.f_A11[0].f_A3[2]) + (3));
    af_r.f_A61[2] = (float)((p_P3.f_A23[2]) + (1));
    af_r.f_A61[3] = (float)(p_P1.f_A11[1].f_A7[0]);
    af_r.f_A63[0] = (int32_t)((p_P1.f_A11[1].f_A9[0]) + (3));
    af_r.f_A63[1] = (int32_t)((p_P1.f_A11[1].f_L4) + (p_P4.f_S44.f_A42[1]));
    af_r.f_A63[2] = (int32_t)((p_P4.f_S44.f_S39.f_A36[0]) + (p_P3.f_S32.f_L31));
    af_r.f_A63[3] = (int32_t)(p_P3.f_A23[3]);
    return af_r;
}
