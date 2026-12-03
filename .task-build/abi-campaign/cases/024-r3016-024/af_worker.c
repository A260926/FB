/* AUTO-GENERATED two-direction oracle worker for case r3016-024. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;
extern af_arg_P2_t af_obs_P2;
extern af_arg_P3_t af_obs_P3;
extern af_arg_P4_t af_obs_P4;
extern af_arg_P5_t af_obs_P5;
extern af_arg_P6_t af_obs_P6;
extern af_arg_P7_t af_obs_P7;
extern af_arg_P8_t af_obs_P8;
extern af_arg_P9_t af_obs_P9;
extern af_arg_P10_t af_obs_P10;
extern af_arg_P11_t af_obs_P11;

static uint64_t af_guard_magic(const char *s) {
    uint64_t h = UINT64_C(1469598103934665603);
    while (*s) { h ^= (unsigned char)*s++; h *= UINT64_C(1099511628211); }
    return UINT64_C(0xAF00000000000000) | (h & UINT64_C(0x00FFFFFFFFFFFFFF));
}

static void af_check_guard(uint64_t got, uint64_t want, const char *dir, const char *ident, unsigned *cnt) {
    ++*cnt;
    if (got != want) printf("AFDIFF category=sentinel dir=%s id=%s path=%s want=%016llx got=%016llx\n",
        dir, ident, ident,
        (unsigned long long)want, (unsigned long long)got);
}

static ffi_type *af_ffi_S4_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S4 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S4_el };

static ffi_type *af_ffi_S12_el[] = {
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S12 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S12_el };

static ffi_type *af_ffi_S22_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint8,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S22 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S22_el };

static ffi_type *af_ffi_S24_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_uint16,
    &af_ffi_S22,
    NULL
};
static ffi_type af_ffi_S24 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S24_el };

static ffi_type *af_ffi_S30_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S30 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S30_el };

static ffi_type *af_ffi_S34_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S34 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S34_el };

static ffi_type *af_ffi_S39_el[] = {
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S39 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S39_el };

static ffi_type *af_ffi_S52_el[] = {
    &ffi_type_sint8,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S52 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S52_el };

static ffi_type *af_ffi_S53_el[] = {
    &ffi_type_sint32,
    &af_ffi_S52,
    NULL
};
static ffi_type af_ffi_S53 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S53_el };

static ffi_type *af_ffi_S54_el[] = {
    &af_ffi_S34,
    &ffi_type_double,
    &ffi_type_double,
    &af_ffi_S39,
    &af_ffi_S39,
    &af_ffi_S39,
    &af_ffi_S39,
    &af_ffi_S53,
    NULL
};
static ffi_type af_ffi_S54 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S54_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S4, af_off);
        printf("FL S4 %zu %u\n", (size_t)af_ffi_S4.size, (unsigned)af_ffi_S4.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S4.elements[af_i] != NULL) {
                printf("FO S4 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S4 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S12, af_off);
        printf("FL S12 %zu %u\n", (size_t)af_ffi_S12.size, (unsigned)af_ffi_S12.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S12.elements[af_i] != NULL) {
                printf("FO S12 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S12 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S24, af_off);
        printf("FL S24 %zu %u\n", (size_t)af_ffi_S24.size, (unsigned)af_ffi_S24.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S24.elements[af_i] != NULL) {
                printf("FO S24 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S24 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S22, af_off);
        printf("FL S22 %zu %u\n", (size_t)af_ffi_S22.size, (unsigned)af_ffi_S22.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S22.elements[af_i] != NULL) {
                printf("FO S22 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S22 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S30, af_off);
        printf("FL S30 %zu %u\n", (size_t)af_ffi_S30.size, (unsigned)af_ffi_S30.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S30.elements[af_i] != NULL) {
                printf("FO S30 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S30 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S54, af_off);
        printf("FL S54 %zu %u\n", (size_t)af_ffi_S54.size, (unsigned)af_ffi_S54.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S54.elements[af_i] != NULL) {
                printf("FO S54 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S54 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S34, af_off);
        printf("FL S34 %zu %u\n", (size_t)af_ffi_S34.size, (unsigned)af_ffi_S34.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S34.elements[af_i] != NULL) {
                printf("FO S34 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S34 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S39, af_off);
        printf("FL S39 %zu %u\n", (size_t)af_ffi_S39.size, (unsigned)af_ffi_S39.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S39.elements[af_i] != NULL) {
                printf("FO S39 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S39 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S53, af_off);
        printf("FL S53 %zu %u\n", (size_t)af_ffi_S53.size, (unsigned)af_ffi_S53.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S53.elements[af_i] != NULL) {
                printf("FO S53 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S53 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S52, af_off);
        printf("FL S52 %zu %u\n", (size_t)af_ffi_S52.size, (unsigned)af_ffi_S52.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S52.elements[af_i] != NULL) {
                printf("FO S52 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S52 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
    af_R_t af_r;
    af_r = (uint64_t)((p_P7.f_A23[0].f_A21[1]) + (p_P7.f_A23[0].f_A21[2]));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x000000003e000000ULL; memcpy(&(*dst).f_L1, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L2, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_L3, &af_b, 1); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L7, &af_b, 4); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_L8, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A10[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A10[1], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_L11, &af_b, 1); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A16[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000040000000ULL; memcpy(&(*dst).f_A16[1], &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_A16[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L17, &af_b, 2); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A23[0].f_L18, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A23[0].f_L19, &af_b, 1); }
    { uint64_t af_b = 0xc000000000000000ULL; memcpy(&(*dst).f_A23[0].f_A21[0], &af_b, 8); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_A23[0].f_A21[1], &af_b, 8); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_A23[0].f_A21[2], &af_b, 8); }
    { uint64_t af_b = 0x4040000000000000ULL; memcpy(&(*dst).f_A23[0].f_A21[3], &af_b, 8); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_L26, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A28[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A28[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_L29, &af_b, 2); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P11(af_arg_P11_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S34.f_A33[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_S34.f_A33[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S34.f_A33[2], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S34.f_A33[3], &af_b, 4); }
    { uint64_t af_b = 0xbff0000000000000ULL; memcpy(&(*dst).f_A36[0], &af_b, 8); }
    { uint64_t af_b = 0xc008000000000000ULL; memcpy(&(*dst).f_L37, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A40[0].f_L38, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A40[1].f_L38, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A40[2].f_L38, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A40[3].f_L38, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S53.f_L41, &af_b, 4); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S53.f_S52.f_A43[0], &af_b, 1); }
    { uint64_t af_b = 0x4020000000000000ULL; memcpy(&(*dst).f_S53.f_S52.f_A45[0], &af_b, 8); }
    { uint64_t af_b = 0x401f000000000000ULL; memcpy(&(*dst).f_S53.f_S52.f_A45[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S53.f_S52.f_A47[0], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S53.f_S52.f_A49[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_S53.f_S52.f_A51[0], &af_b, 4); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9, p_P10, p_P11);
}

static void af_closure_cb(ffi_cif *cif, void *out, void **args, void *ctx) {
    (void)cif; (void)ctx;
    af_arg_P0_t l_P0;
    af_arg_P1_t l_P1;
    af_arg_P2_t l_P2;
    af_arg_P3_t l_P3;
    af_arg_P4_t l_P4;
    af_arg_P5_t l_P5;
    af_arg_P6_t l_P6;
    af_arg_P7_t l_P7;
    af_arg_P8_t l_P8;
    af_arg_P9_t l_P9;
    af_arg_P10_t l_P10;
    af_arg_P11_t l_P11;
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    memcpy(&l_P2, args[2], sizeof(l_P2));
    memcpy(&l_P3, args[3], sizeof(l_P3));
    memcpy(&l_P4, args[4], sizeof(l_P4));
    memcpy(&l_P5, args[5], sizeof(l_P5));
    memcpy(&l_P6, args[6], sizeof(l_P6));
    memcpy(&l_P7, args[7], sizeof(l_P7));
    memcpy(&l_P8, args[8], sizeof(l_P8));
    memcpy(&l_P9, args[9], sizeof(l_P9));
    memcpy(&l_P10, args[10], sizeof(l_P10));
    memcpy(&l_P11, args[11], sizeof(l_P11));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4, l_P5, l_P6, l_P7, l_P8, l_P9, l_P10, l_P11);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9, p_P10, p_P11);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r3016-024\n");
    af_native_dump_layout(stdout);
    af_emit_ffi_layout();

    struct af_w_P0 { uint64_t g0; af_arg_P0_t v; uint64_t g1; };
    static struct af_w_P0 af_wc_P0, af_wl_P0, af_wp_P0;
    struct af_w_P1 { uint64_t g0; af_arg_P1_t v; uint64_t g1; };
    static struct af_w_P1 af_wc_P1, af_wl_P1, af_wp_P1;
    struct af_w_P2 { uint64_t g0; af_arg_P2_t v; uint64_t g1; };
    static struct af_w_P2 af_wc_P2, af_wl_P2, af_wp_P2;
    struct af_w_P3 { uint64_t g0; af_arg_P3_t v; uint64_t g1; };
    static struct af_w_P3 af_wc_P3, af_wl_P3, af_wp_P3;
    struct af_w_P4 { uint64_t g0; af_arg_P4_t v; uint64_t g1; };
    static struct af_w_P4 af_wc_P4, af_wl_P4, af_wp_P4;
    struct af_w_P5 { uint64_t g0; af_arg_P5_t v; uint64_t g1; };
    static struct af_w_P5 af_wc_P5, af_wl_P5, af_wp_P5;
    struct af_w_P6 { uint64_t g0; af_arg_P6_t v; uint64_t g1; };
    static struct af_w_P6 af_wc_P6, af_wl_P6, af_wp_P6;
    struct af_w_P7 { uint64_t g0; af_arg_P7_t v; uint64_t g1; };
    static struct af_w_P7 af_wc_P7, af_wl_P7, af_wp_P7;
    struct af_w_P8 { uint64_t g0; af_arg_P8_t v; uint64_t g1; };
    static struct af_w_P8 af_wc_P8, af_wl_P8, af_wp_P8;
    struct af_w_P9 { uint64_t g0; af_arg_P9_t v; uint64_t g1; };
    static struct af_w_P9 af_wc_P9, af_wl_P9, af_wp_P9;
    struct af_w_P10 { uint64_t g0; af_arg_P10_t v; uint64_t g1; };
    static struct af_w_P10 af_wc_P10, af_wl_P10, af_wp_P10;
    struct af_w_P11 { uint64_t g0; af_arg_P11_t v; uint64_t g1; };
    static struct af_w_P11 af_wc_P11, af_wl_P11, af_wp_P11;
    struct af_rs_w { uint64_t g0; ffi_arg slot; uint64_t g1; };
    static struct af_rs_w af_rs_call;
    struct af_rc_w { uint64_t g0; af_R_t v; uint64_t g1; };
    static struct af_rc_w af_rc_cl;
    af_load_P0(&af_wc_P0.v);
    af_load_P0(&af_wl_P0.v);
    af_load_P0(&af_wp_P0.v);
    af_load_P1(&af_wc_P1.v);
    af_load_P1(&af_wl_P1.v);
    af_load_P1(&af_wp_P1.v);
    af_load_P2(&af_wc_P2.v);
    af_load_P2(&af_wl_P2.v);
    af_load_P2(&af_wp_P2.v);
    af_load_P3(&af_wc_P3.v);
    af_load_P3(&af_wl_P3.v);
    af_load_P3(&af_wp_P3.v);
    af_load_P4(&af_wc_P4.v);
    af_load_P4(&af_wl_P4.v);
    af_load_P4(&af_wp_P4.v);
    af_load_P5(&af_wc_P5.v);
    af_load_P5(&af_wl_P5.v);
    af_load_P5(&af_wp_P5.v);
    af_load_P6(&af_wc_P6.v);
    af_load_P6(&af_wl_P6.v);
    af_load_P6(&af_wp_P6.v);
    af_load_P7(&af_wc_P7.v);
    af_load_P7(&af_wl_P7.v);
    af_load_P7(&af_wp_P7.v);
    af_load_P8(&af_wc_P8.v);
    af_load_P8(&af_wl_P8.v);
    af_load_P8(&af_wp_P8.v);
    af_load_P9(&af_wc_P9.v);
    af_load_P9(&af_wl_P9.v);
    af_load_P9(&af_wp_P9.v);
    af_load_P10(&af_wc_P10.v);
    af_load_P10(&af_wl_P10.v);
    af_load_P10(&af_wp_P10.v);
    af_load_P11(&af_wc_P11.v);
    af_load_P11(&af_wl_P11.v);
    af_load_P11(&af_wp_P11.v);
    af_wc_P0.g0 = af_guard_magic("arg:P0:call:g0"); af_wc_P0.g1 = af_guard_magic("arg:P0:call:g1");
    af_wl_P0.g0 = af_guard_magic("arg:P0:closure:g0"); af_wl_P0.g1 = af_guard_magic("arg:P0:closure:g1");
    af_wp_P0.g0 = af_guard_magic("arg:P0:pristine:g0"); af_wp_P0.g1 = af_guard_magic("arg:P0:pristine:g1");
    af_wc_P1.g0 = af_guard_magic("arg:P1:call:g0"); af_wc_P1.g1 = af_guard_magic("arg:P1:call:g1");
    af_wl_P1.g0 = af_guard_magic("arg:P1:closure:g0"); af_wl_P1.g1 = af_guard_magic("arg:P1:closure:g1");
    af_wp_P1.g0 = af_guard_magic("arg:P1:pristine:g0"); af_wp_P1.g1 = af_guard_magic("arg:P1:pristine:g1");
    af_wc_P2.g0 = af_guard_magic("arg:P2:call:g0"); af_wc_P2.g1 = af_guard_magic("arg:P2:call:g1");
    af_wl_P2.g0 = af_guard_magic("arg:P2:closure:g0"); af_wl_P2.g1 = af_guard_magic("arg:P2:closure:g1");
    af_wp_P2.g0 = af_guard_magic("arg:P2:pristine:g0"); af_wp_P2.g1 = af_guard_magic("arg:P2:pristine:g1");
    af_wc_P3.g0 = af_guard_magic("arg:P3:call:g0"); af_wc_P3.g1 = af_guard_magic("arg:P3:call:g1");
    af_wl_P3.g0 = af_guard_magic("arg:P3:closure:g0"); af_wl_P3.g1 = af_guard_magic("arg:P3:closure:g1");
    af_wp_P3.g0 = af_guard_magic("arg:P3:pristine:g0"); af_wp_P3.g1 = af_guard_magic("arg:P3:pristine:g1");
    af_wc_P4.g0 = af_guard_magic("arg:P4:call:g0"); af_wc_P4.g1 = af_guard_magic("arg:P4:call:g1");
    af_wl_P4.g0 = af_guard_magic("arg:P4:closure:g0"); af_wl_P4.g1 = af_guard_magic("arg:P4:closure:g1");
    af_wp_P4.g0 = af_guard_magic("arg:P4:pristine:g0"); af_wp_P4.g1 = af_guard_magic("arg:P4:pristine:g1");
    af_wc_P5.g0 = af_guard_magic("arg:P5:call:g0"); af_wc_P5.g1 = af_guard_magic("arg:P5:call:g1");
    af_wl_P5.g0 = af_guard_magic("arg:P5:closure:g0"); af_wl_P5.g1 = af_guard_magic("arg:P5:closure:g1");
    af_wp_P5.g0 = af_guard_magic("arg:P5:pristine:g0"); af_wp_P5.g1 = af_guard_magic("arg:P5:pristine:g1");
    af_wc_P6.g0 = af_guard_magic("arg:P6:call:g0"); af_wc_P6.g1 = af_guard_magic("arg:P6:call:g1");
    af_wl_P6.g0 = af_guard_magic("arg:P6:closure:g0"); af_wl_P6.g1 = af_guard_magic("arg:P6:closure:g1");
    af_wp_P6.g0 = af_guard_magic("arg:P6:pristine:g0"); af_wp_P6.g1 = af_guard_magic("arg:P6:pristine:g1");
    af_wc_P7.g0 = af_guard_magic("arg:P7:call:g0"); af_wc_P7.g1 = af_guard_magic("arg:P7:call:g1");
    af_wl_P7.g0 = af_guard_magic("arg:P7:closure:g0"); af_wl_P7.g1 = af_guard_magic("arg:P7:closure:g1");
    af_wp_P7.g0 = af_guard_magic("arg:P7:pristine:g0"); af_wp_P7.g1 = af_guard_magic("arg:P7:pristine:g1");
    af_wc_P8.g0 = af_guard_magic("arg:P8:call:g0"); af_wc_P8.g1 = af_guard_magic("arg:P8:call:g1");
    af_wl_P8.g0 = af_guard_magic("arg:P8:closure:g0"); af_wl_P8.g1 = af_guard_magic("arg:P8:closure:g1");
    af_wp_P8.g0 = af_guard_magic("arg:P8:pristine:g0"); af_wp_P8.g1 = af_guard_magic("arg:P8:pristine:g1");
    af_wc_P9.g0 = af_guard_magic("arg:P9:call:g0"); af_wc_P9.g1 = af_guard_magic("arg:P9:call:g1");
    af_wl_P9.g0 = af_guard_magic("arg:P9:closure:g0"); af_wl_P9.g1 = af_guard_magic("arg:P9:closure:g1");
    af_wp_P9.g0 = af_guard_magic("arg:P9:pristine:g0"); af_wp_P9.g1 = af_guard_magic("arg:P9:pristine:g1");
    af_wc_P10.g0 = af_guard_magic("arg:P10:call:g0"); af_wc_P10.g1 = af_guard_magic("arg:P10:call:g1");
    af_wl_P10.g0 = af_guard_magic("arg:P10:closure:g0"); af_wl_P10.g1 = af_guard_magic("arg:P10:closure:g1");
    af_wp_P10.g0 = af_guard_magic("arg:P10:pristine:g0"); af_wp_P10.g1 = af_guard_magic("arg:P10:pristine:g1");
    af_wc_P11.g0 = af_guard_magic("arg:P11:call:g0"); af_wc_P11.g1 = af_guard_magic("arg:P11:call:g1");
    af_wl_P11.g0 = af_guard_magic("arg:P11:closure:g0"); af_wl_P11.g1 = af_guard_magic("arg:P11:closure:g1");
    af_wp_P11.g0 = af_guard_magic("arg:P11:pristine:g0"); af_wp_P11.g1 = af_guard_magic("arg:P11:pristine:g1");
    af_rs_call.g0 = af_guard_magic("ret:call:g0"); af_rs_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &ffi_type_sint8;
    af_argtypes[1] = &af_ffi_S4;
    af_argtypes[2] = &ffi_type_sint8;
    af_argtypes[3] = &ffi_type_double;
    af_argtypes[4] = &af_ffi_S12;
    af_argtypes[5] = &ffi_type_float;
    af_argtypes[6] = &ffi_type_sint32;
    af_argtypes[7] = &af_ffi_S24;
    af_argtypes[8] = &ffi_type_sint32;
    af_argtypes[9] = &af_ffi_S30;
    af_argtypes[10] = &ffi_type_sint8;
    af_argtypes[11] = &af_ffi_S54;
    af_argtypes[12] = NULL;
    ffi_type *af_rtype = &ffi_type_uint64;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 12, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_vals[2] = &af_wc_P2.v;
    af_vals[3] = &af_wc_P3.v;
    af_vals[4] = &af_wc_P4.v;
    af_vals[5] = &af_wc_P5.v;
    af_vals[6] = &af_wc_P6.v;
    af_vals[7] = &af_wc_P7.v;
    af_vals[8] = &af_wc_P8.v;
    af_vals[9] = &af_wc_P9.v;
    af_vals[10] = &af_wc_P10.v;
    af_vals[11] = &af_wc_P11.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v, af_wp_P10.v, af_wp_P11.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v, af_wp_P10.v, af_wp_P11.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir, 8); memcpy(&af_w, &af_exp, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L55 path=RET/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    af_check_guard(af_wp_P0.g0, af_guard_magic("arg:P0:pristine:g0"), "direct", "arg:P0:pristine:g0", &n_direct);
    af_check_guard(af_wp_P0.g1, af_guard_magic("arg:P0:pristine:g1"), "direct", "arg:P0:pristine:g1", &n_direct);
    af_check_guard(af_wp_P1.g0, af_guard_magic("arg:P1:pristine:g0"), "direct", "arg:P1:pristine:g0", &n_direct);
    af_check_guard(af_wp_P1.g1, af_guard_magic("arg:P1:pristine:g1"), "direct", "arg:P1:pristine:g1", &n_direct);
    af_check_guard(af_wp_P2.g0, af_guard_magic("arg:P2:pristine:g0"), "direct", "arg:P2:pristine:g0", &n_direct);
    af_check_guard(af_wp_P2.g1, af_guard_magic("arg:P2:pristine:g1"), "direct", "arg:P2:pristine:g1", &n_direct);
    af_check_guard(af_wp_P3.g0, af_guard_magic("arg:P3:pristine:g0"), "direct", "arg:P3:pristine:g0", &n_direct);
    af_check_guard(af_wp_P3.g1, af_guard_magic("arg:P3:pristine:g1"), "direct", "arg:P3:pristine:g1", &n_direct);
    af_check_guard(af_wp_P4.g0, af_guard_magic("arg:P4:pristine:g0"), "direct", "arg:P4:pristine:g0", &n_direct);
    af_check_guard(af_wp_P4.g1, af_guard_magic("arg:P4:pristine:g1"), "direct", "arg:P4:pristine:g1", &n_direct);
    af_check_guard(af_wp_P5.g0, af_guard_magic("arg:P5:pristine:g0"), "direct", "arg:P5:pristine:g0", &n_direct);
    af_check_guard(af_wp_P5.g1, af_guard_magic("arg:P5:pristine:g1"), "direct", "arg:P5:pristine:g1", &n_direct);
    af_check_guard(af_wp_P6.g0, af_guard_magic("arg:P6:pristine:g0"), "direct", "arg:P6:pristine:g0", &n_direct);
    af_check_guard(af_wp_P6.g1, af_guard_magic("arg:P6:pristine:g1"), "direct", "arg:P6:pristine:g1", &n_direct);
    af_check_guard(af_wp_P7.g0, af_guard_magic("arg:P7:pristine:g0"), "direct", "arg:P7:pristine:g0", &n_direct);
    af_check_guard(af_wp_P7.g1, af_guard_magic("arg:P7:pristine:g1"), "direct", "arg:P7:pristine:g1", &n_direct);
    af_check_guard(af_wp_P8.g0, af_guard_magic("arg:P8:pristine:g0"), "direct", "arg:P8:pristine:g0", &n_direct);
    af_check_guard(af_wp_P8.g1, af_guard_magic("arg:P8:pristine:g1"), "direct", "arg:P8:pristine:g1", &n_direct);
    af_check_guard(af_wp_P9.g0, af_guard_magic("arg:P9:pristine:g0"), "direct", "arg:P9:pristine:g0", &n_direct);
    af_check_guard(af_wp_P9.g1, af_guard_magic("arg:P9:pristine:g1"), "direct", "arg:P9:pristine:g1", &n_direct);
    af_check_guard(af_wp_P10.g0, af_guard_magic("arg:P10:pristine:g0"), "direct", "arg:P10:pristine:g0", &n_direct);
    af_check_guard(af_wp_P10.g1, af_guard_magic("arg:P10:pristine:g1"), "direct", "arg:P10:pristine:g1", &n_direct);
    af_check_guard(af_wp_P11.g0, af_guard_magic("arg:P11:pristine:g0"), "direct", "arg:P11:pristine:g0", &n_direct);
    af_check_guard(af_wp_P11.g1, af_guard_magic("arg:P11:pristine:g1"), "direct", "arg:P11:pristine:g1", &n_direct);
    ffi_call(&af_cif, FFI_FN(af_native_fn), &af_rs_call.slot, af_vals);
    af_check_guard(af_wc_P0.g0, af_guard_magic("arg:P0:call:g0"), "call", "arg:P0:call:g0", &n_call);
    af_check_guard(af_wc_P0.g1, af_guard_magic("arg:P0:call:g1"), "call", "arg:P0:call:g1", &n_call);
    af_check_guard(af_wc_P1.g0, af_guard_magic("arg:P1:call:g0"), "call", "arg:P1:call:g0", &n_call);
    af_check_guard(af_wc_P1.g1, af_guard_magic("arg:P1:call:g1"), "call", "arg:P1:call:g1", &n_call);
    af_check_guard(af_wc_P2.g0, af_guard_magic("arg:P2:call:g0"), "call", "arg:P2:call:g0", &n_call);
    af_check_guard(af_wc_P2.g1, af_guard_magic("arg:P2:call:g1"), "call", "arg:P2:call:g1", &n_call);
    af_check_guard(af_wc_P3.g0, af_guard_magic("arg:P3:call:g0"), "call", "arg:P3:call:g0", &n_call);
    af_check_guard(af_wc_P3.g1, af_guard_magic("arg:P3:call:g1"), "call", "arg:P3:call:g1", &n_call);
    af_check_guard(af_wc_P4.g0, af_guard_magic("arg:P4:call:g0"), "call", "arg:P4:call:g0", &n_call);
    af_check_guard(af_wc_P4.g1, af_guard_magic("arg:P4:call:g1"), "call", "arg:P4:call:g1", &n_call);
    af_check_guard(af_wc_P5.g0, af_guard_magic("arg:P5:call:g0"), "call", "arg:P5:call:g0", &n_call);
    af_check_guard(af_wc_P5.g1, af_guard_magic("arg:P5:call:g1"), "call", "arg:P5:call:g1", &n_call);
    af_check_guard(af_wc_P6.g0, af_guard_magic("arg:P6:call:g0"), "call", "arg:P6:call:g0", &n_call);
    af_check_guard(af_wc_P6.g1, af_guard_magic("arg:P6:call:g1"), "call", "arg:P6:call:g1", &n_call);
    af_check_guard(af_wc_P7.g0, af_guard_magic("arg:P7:call:g0"), "call", "arg:P7:call:g0", &n_call);
    af_check_guard(af_wc_P7.g1, af_guard_magic("arg:P7:call:g1"), "call", "arg:P7:call:g1", &n_call);
    af_check_guard(af_wc_P8.g0, af_guard_magic("arg:P8:call:g0"), "call", "arg:P8:call:g0", &n_call);
    af_check_guard(af_wc_P8.g1, af_guard_magic("arg:P8:call:g1"), "call", "arg:P8:call:g1", &n_call);
    af_check_guard(af_wc_P9.g0, af_guard_magic("arg:P9:call:g0"), "call", "arg:P9:call:g0", &n_call);
    af_check_guard(af_wc_P9.g1, af_guard_magic("arg:P9:call:g1"), "call", "arg:P9:call:g1", &n_call);
    af_check_guard(af_wc_P10.g0, af_guard_magic("arg:P10:call:g0"), "call", "arg:P10:call:g0", &n_call);
    af_check_guard(af_wc_P10.g1, af_guard_magic("arg:P10:call:g1"), "call", "arg:P10:call:g1", &n_call);
    af_check_guard(af_wc_P11.g0, af_guard_magic("arg:P11:call:g0"), "call", "arg:P11:call:g0", &n_call);
    af_check_guard(af_wc_P11.g1, af_guard_magic("arg:P11:call:g1"), "call", "arg:P11:call:g1", &n_call);
    af_check_guard(af_rs_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rs_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 1); memcpy(&af_w, &af_wc_P0.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 4); memcpy(&af_w, &af_wc_P1.v.f_L1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L2, 1); memcpy(&af_w, &af_wc_P1.v.f_L2, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P1/S4/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L3, 1); memcpy(&af_w, &af_wc_P1.v.f_L3, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P1/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 1); memcpy(&af_w, &af_wc_P2.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P2/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 8); memcpy(&af_w, &af_wc_P3.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=P3/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L7, 4); memcpy(&af_w, &af_wc_P4.v.f_L7, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P4/S12/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L8, 4); memcpy(&af_w, &af_wc_P4.v.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P4/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A10[0], 2); memcpy(&af_w, &af_wc_P4.v.f_A10[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=P4/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A10[1], 2); memcpy(&af_w, &af_wc_P4.v.f_A10[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=P4/S12/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L11, 1); memcpy(&af_w, &af_wc_P4.v.f_L11, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P4/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 4); memcpy(&af_w, &af_wc_P5.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P5/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 4); memcpy(&af_w, &af_wc_P6.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P6/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A16[0], 4); memcpy(&af_w, &af_wc_P7.v.f_A16[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[0] path=P7/S24/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A16[1], 4); memcpy(&af_w, &af_wc_P7.v.f_A16[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[1] path=P7/S24/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A16[2], 4); memcpy(&af_w, &af_wc_P7.v.f_A16[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[2] path=P7/S24/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L17, 2); memcpy(&af_w, &af_wc_P7.v.f_L17, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P7/S24/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_L18, 4); memcpy(&af_w, &af_wc_P7.v.f_A23[0].f_L18, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=P7/S24/A23[0]/S22/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_L19, 1); memcpy(&af_w, &af_wc_P7.v.f_A23[0].f_L19, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=P7/S24/A23[0]/S22/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_A21[0], 8); memcpy(&af_w, &af_wc_P7.v.f_A23[0].f_A21[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0][0] path=P7/S24/A23[0]/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_A21[1], 8); memcpy(&af_w, &af_wc_P7.v.f_A23[0].f_A21[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0][1] path=P7/S24/A23[0]/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_A21[2], 8); memcpy(&af_w, &af_wc_P7.v.f_A23[0].f_A21[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0][2] path=P7/S24/A23[0]/S22/A21[2]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_A21[3], 8); memcpy(&af_w, &af_wc_P7.v.f_A23[0].f_A21[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0][3] path=P7/S24/A23[0]/S22/A21[3]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 4); memcpy(&af_w, &af_wc_P8.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P8/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L26, 4); memcpy(&af_w, &af_wc_P9.v.f_L26, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P9/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A28[0], 1); memcpy(&af_w, &af_wc_P9.v.f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0] path=P9/S30/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A28[1], 1); memcpy(&af_w, &af_wc_P9.v.f_A28[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[1] path=P9/S30/A28[1]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L29, 2); memcpy(&af_w, &af_wc_P9.v.f_L29, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P9/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10, 1); memcpy(&af_w, &af_wc_P10.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=P10/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S34.f_A33[0], 4); memcpy(&af_w, &af_wc_P11.v.f_S34.f_A33[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0] path=P11/S54/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S34.f_A33[1], 4); memcpy(&af_w, &af_wc_P11.v.f_S34.f_A33[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[1] path=P11/S54/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S34.f_A33[2], 4); memcpy(&af_w, &af_wc_P11.v.f_S34.f_A33[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[2] path=P11/S54/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S34.f_A33[3], 4); memcpy(&af_w, &af_wc_P11.v.f_S34.f_A33[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[3] path=P11/S54/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A36[0], 8); memcpy(&af_w, &af_wc_P11.v.f_A36[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[0] path=P11/S54/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L37, 8); memcpy(&af_w, &af_wc_P11.v.f_L37, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=P11/S54/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A40[0].f_L38, 2); memcpy(&af_w, &af_wc_P11.v.f_A40[0].f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[0] path=P11/S54/A40[0]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A40[1].f_L38, 2); memcpy(&af_w, &af_wc_P11.v.f_A40[1].f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[1] path=P11/S54/A40[1]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A40[2].f_L38, 2); memcpy(&af_w, &af_wc_P11.v.f_A40[2].f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[2] path=P11/S54/A40[2]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A40[3].f_L38, 2); memcpy(&af_w, &af_wc_P11.v.f_A40[3].f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[3] path=P11/S54/A40[3]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_L41, 4); memcpy(&af_w, &af_wc_P11.v.f_S53.f_L41, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=P11/S54/S53/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A43[0], 1); memcpy(&af_w, &af_wc_P11.v.f_S53.f_S52.f_A43[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[0] path=P11/S54/S53/S52/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A45[0], 8); memcpy(&af_w, &af_wc_P11.v.f_S53.f_S52.f_A45[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[0] path=P11/S54/S53/S52/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A45[1], 8); memcpy(&af_w, &af_wc_P11.v.f_S53.f_S52.f_A45[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[1] path=P11/S54/S53/S52/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A47[0], 1); memcpy(&af_w, &af_wc_P11.v.f_S53.f_S52.f_A47[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0] path=P11/S54/S53/S52/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A49[0], 1); memcpy(&af_w, &af_wc_P11.v.f_S53.f_S52.f_A49[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0] path=P11/S54/S53/S52/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A51[0], 4); memcpy(&af_w, &af_wc_P11.v.f_S53.f_S52.f_A51[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50[0] path=P11/S54/S53/S52/A51[0]/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 1); memcpy(&af_w, &af_wp_P0.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L1, 4); memcpy(&af_w, &af_wp_P1.v.f_L1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L2, 1); memcpy(&af_w, &af_wp_P1.v.f_L2, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P1/S4/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L3, 1); memcpy(&af_w, &af_wp_P1.v.f_L3, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P1/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 1); memcpy(&af_w, &af_wp_P2.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P2/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v, 8); memcpy(&af_w, &af_wp_P3.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=preserve:P3/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L7, 4); memcpy(&af_w, &af_wp_P4.v.f_L7, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P4/S12/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L8, 4); memcpy(&af_w, &af_wp_P4.v.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P4/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A10[0], 2); memcpy(&af_w, &af_wp_P4.v.f_A10[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=preserve:P4/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A10[1], 2); memcpy(&af_w, &af_wp_P4.v.f_A10[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=preserve:P4/S12/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L11, 1); memcpy(&af_w, &af_wp_P4.v.f_L11, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P4/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v, 4); memcpy(&af_w, &af_wp_P5.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P5/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v, 4); memcpy(&af_w, &af_wp_P6.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P6/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A16[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A16[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[0] path=preserve:P7/S24/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A16[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A16[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[1] path=preserve:P7/S24/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A16[2], 4); memcpy(&af_w, &af_wp_P7.v.f_A16[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[2] path=preserve:P7/S24/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_L17, 2); memcpy(&af_w, &af_wp_P7.v.f_L17, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P7/S24/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A23[0].f_L18, 4); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_L18, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=preserve:P7/S24/A23[0]/S22/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A23[0].f_L19, 1); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_L19, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=preserve:P7/S24/A23[0]/S22/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A23[0].f_A21[0], 8); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_A21[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0][0] path=preserve:P7/S24/A23[0]/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A23[0].f_A21[1], 8); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_A21[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0][1] path=preserve:P7/S24/A23[0]/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A23[0].f_A21[2], 8); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_A21[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0][2] path=preserve:P7/S24/A23[0]/S22/A21[2]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A23[0].f_A21[3], 8); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_A21[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0][3] path=preserve:P7/S24/A23[0]/S22/A21[3]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v, 4); memcpy(&af_w, &af_wp_P8.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P8/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_L26, 4); memcpy(&af_w, &af_wp_P9.v.f_L26, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P9/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A28[0], 1); memcpy(&af_w, &af_wp_P9.v.f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0] path=preserve:P9/S30/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A28[1], 1); memcpy(&af_w, &af_wp_P9.v.f_A28[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[1] path=preserve:P9/S30/A28[1]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_L29, 2); memcpy(&af_w, &af_wp_P9.v.f_L29, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P9/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v, 1); memcpy(&af_w, &af_wp_P10.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=preserve:P10/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S34.f_A33[0], 4); memcpy(&af_w, &af_wp_P11.v.f_S34.f_A33[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0] path=preserve:P11/S54/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S34.f_A33[1], 4); memcpy(&af_w, &af_wp_P11.v.f_S34.f_A33[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[1] path=preserve:P11/S54/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S34.f_A33[2], 4); memcpy(&af_w, &af_wp_P11.v.f_S34.f_A33[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[2] path=preserve:P11/S54/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S34.f_A33[3], 4); memcpy(&af_w, &af_wp_P11.v.f_S34.f_A33[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[3] path=preserve:P11/S54/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_A36[0], 8); memcpy(&af_w, &af_wp_P11.v.f_A36[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[0] path=preserve:P11/S54/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_L37, 8); memcpy(&af_w, &af_wp_P11.v.f_L37, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=preserve:P11/S54/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_A40[0].f_L38, 2); memcpy(&af_w, &af_wp_P11.v.f_A40[0].f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[0] path=preserve:P11/S54/A40[0]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_A40[1].f_L38, 2); memcpy(&af_w, &af_wp_P11.v.f_A40[1].f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[1] path=preserve:P11/S54/A40[1]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_A40[2].f_L38, 2); memcpy(&af_w, &af_wp_P11.v.f_A40[2].f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[2] path=preserve:P11/S54/A40[2]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_A40[3].f_L38, 2); memcpy(&af_w, &af_wp_P11.v.f_A40[3].f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[3] path=preserve:P11/S54/A40[3]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S53.f_L41, 4); memcpy(&af_w, &af_wp_P11.v.f_S53.f_L41, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=preserve:P11/S54/S53/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S53.f_S52.f_A43[0], 1); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A43[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[0] path=preserve:P11/S54/S53/S52/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S53.f_S52.f_A45[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A45[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[0] path=preserve:P11/S54/S53/S52/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S53.f_S52.f_A45[1], 8); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A45[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[1] path=preserve:P11/S54/S53/S52/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S53.f_S52.f_A47[0], 1); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A47[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0] path=preserve:P11/S54/S53/S52/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S53.f_S52.f_A49[0], 1); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A49[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0] path=preserve:P11/S54/S53/S52/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S53.f_S52.f_A51[0], 4); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A51[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50[0] path=preserve:P11/S54/S53/S52/A51[0]/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 8); memcpy(&af_w, &af_exp, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L55 path=RET/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v, af_wl_P5.v, af_wl_P6.v, af_wl_P7.v, af_wl_P8.v, af_wl_P9.v, af_wl_P10.v, af_wl_P11.v);

    af_check_guard(af_wl_P0.g0, af_guard_magic("arg:P0:closure:g0"), "closure", "arg:P0:closure:g0", &n_clo);
    af_check_guard(af_wl_P0.g1, af_guard_magic("arg:P0:closure:g1"), "closure", "arg:P0:closure:g1", &n_clo);
    af_check_guard(af_wl_P1.g0, af_guard_magic("arg:P1:closure:g0"), "closure", "arg:P1:closure:g0", &n_clo);
    af_check_guard(af_wl_P1.g1, af_guard_magic("arg:P1:closure:g1"), "closure", "arg:P1:closure:g1", &n_clo);
    af_check_guard(af_wl_P2.g0, af_guard_magic("arg:P2:closure:g0"), "closure", "arg:P2:closure:g0", &n_clo);
    af_check_guard(af_wl_P2.g1, af_guard_magic("arg:P2:closure:g1"), "closure", "arg:P2:closure:g1", &n_clo);
    af_check_guard(af_wl_P3.g0, af_guard_magic("arg:P3:closure:g0"), "closure", "arg:P3:closure:g0", &n_clo);
    af_check_guard(af_wl_P3.g1, af_guard_magic("arg:P3:closure:g1"), "closure", "arg:P3:closure:g1", &n_clo);
    af_check_guard(af_wl_P4.g0, af_guard_magic("arg:P4:closure:g0"), "closure", "arg:P4:closure:g0", &n_clo);
    af_check_guard(af_wl_P4.g1, af_guard_magic("arg:P4:closure:g1"), "closure", "arg:P4:closure:g1", &n_clo);
    af_check_guard(af_wl_P5.g0, af_guard_magic("arg:P5:closure:g0"), "closure", "arg:P5:closure:g0", &n_clo);
    af_check_guard(af_wl_P5.g1, af_guard_magic("arg:P5:closure:g1"), "closure", "arg:P5:closure:g1", &n_clo);
    af_check_guard(af_wl_P6.g0, af_guard_magic("arg:P6:closure:g0"), "closure", "arg:P6:closure:g0", &n_clo);
    af_check_guard(af_wl_P6.g1, af_guard_magic("arg:P6:closure:g1"), "closure", "arg:P6:closure:g1", &n_clo);
    af_check_guard(af_wl_P7.g0, af_guard_magic("arg:P7:closure:g0"), "closure", "arg:P7:closure:g0", &n_clo);
    af_check_guard(af_wl_P7.g1, af_guard_magic("arg:P7:closure:g1"), "closure", "arg:P7:closure:g1", &n_clo);
    af_check_guard(af_wl_P8.g0, af_guard_magic("arg:P8:closure:g0"), "closure", "arg:P8:closure:g0", &n_clo);
    af_check_guard(af_wl_P8.g1, af_guard_magic("arg:P8:closure:g1"), "closure", "arg:P8:closure:g1", &n_clo);
    af_check_guard(af_wl_P9.g0, af_guard_magic("arg:P9:closure:g0"), "closure", "arg:P9:closure:g0", &n_clo);
    af_check_guard(af_wl_P9.g1, af_guard_magic("arg:P9:closure:g1"), "closure", "arg:P9:closure:g1", &n_clo);
    af_check_guard(af_wl_P10.g0, af_guard_magic("arg:P10:closure:g0"), "closure", "arg:P10:closure:g0", &n_clo);
    af_check_guard(af_wl_P10.g1, af_guard_magic("arg:P10:closure:g1"), "closure", "arg:P10:closure:g1", &n_clo);
    af_check_guard(af_wl_P11.g0, af_guard_magic("arg:P11:closure:g0"), "closure", "arg:P11:closure:g0", &n_clo);
    af_check_guard(af_wl_P11.g1, af_guard_magic("arg:P11:closure:g1"), "closure", "arg:P11:closure:g1", &n_clo);
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 1); memcpy(&af_w, &af_wl_P0.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 4); memcpy(&af_w, &af_wl_P1.v.f_L1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L2, 1); memcpy(&af_w, &af_wl_P1.v.f_L2, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P1/S4/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L3, 1); memcpy(&af_w, &af_wl_P1.v.f_L3, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P1/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 1); memcpy(&af_w, &af_wl_P2.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P2/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 8); memcpy(&af_w, &af_wl_P3.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=P3/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L7, 4); memcpy(&af_w, &af_wl_P4.v.f_L7, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P4/S12/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L8, 4); memcpy(&af_w, &af_wl_P4.v.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P4/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A10[0], 2); memcpy(&af_w, &af_wl_P4.v.f_A10[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=P4/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A10[1], 2); memcpy(&af_w, &af_wl_P4.v.f_A10[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=P4/S12/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L11, 1); memcpy(&af_w, &af_wl_P4.v.f_L11, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P4/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 4); memcpy(&af_w, &af_wl_P5.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P5/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 4); memcpy(&af_w, &af_wl_P6.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P6/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A16[0], 4); memcpy(&af_w, &af_wl_P7.v.f_A16[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[0] path=P7/S24/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A16[1], 4); memcpy(&af_w, &af_wl_P7.v.f_A16[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[1] path=P7/S24/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A16[2], 4); memcpy(&af_w, &af_wl_P7.v.f_A16[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[2] path=P7/S24/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L17, 2); memcpy(&af_w, &af_wl_P7.v.f_L17, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P7/S24/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_L18, 4); memcpy(&af_w, &af_wl_P7.v.f_A23[0].f_L18, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=P7/S24/A23[0]/S22/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_L19, 1); memcpy(&af_w, &af_wl_P7.v.f_A23[0].f_L19, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=P7/S24/A23[0]/S22/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_A21[0], 8); memcpy(&af_w, &af_wl_P7.v.f_A23[0].f_A21[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0][0] path=P7/S24/A23[0]/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_A21[1], 8); memcpy(&af_w, &af_wl_P7.v.f_A23[0].f_A21[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0][1] path=P7/S24/A23[0]/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_A21[2], 8); memcpy(&af_w, &af_wl_P7.v.f_A23[0].f_A21[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0][2] path=P7/S24/A23[0]/S22/A21[2]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A23[0].f_A21[3], 8); memcpy(&af_w, &af_wl_P7.v.f_A23[0].f_A21[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0][3] path=P7/S24/A23[0]/S22/A21[3]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 4); memcpy(&af_w, &af_wl_P8.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P8/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L26, 4); memcpy(&af_w, &af_wl_P9.v.f_L26, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P9/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A28[0], 1); memcpy(&af_w, &af_wl_P9.v.f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0] path=P9/S30/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A28[1], 1); memcpy(&af_w, &af_wl_P9.v.f_A28[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[1] path=P9/S30/A28[1]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L29, 2); memcpy(&af_w, &af_wl_P9.v.f_L29, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P9/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10, 1); memcpy(&af_w, &af_wl_P10.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=P10/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S34.f_A33[0], 4); memcpy(&af_w, &af_wl_P11.v.f_S34.f_A33[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0] path=P11/S54/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S34.f_A33[1], 4); memcpy(&af_w, &af_wl_P11.v.f_S34.f_A33[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[1] path=P11/S54/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S34.f_A33[2], 4); memcpy(&af_w, &af_wl_P11.v.f_S34.f_A33[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[2] path=P11/S54/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S34.f_A33[3], 4); memcpy(&af_w, &af_wl_P11.v.f_S34.f_A33[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[3] path=P11/S54/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A36[0], 8); memcpy(&af_w, &af_wl_P11.v.f_A36[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[0] path=P11/S54/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L37, 8); memcpy(&af_w, &af_wl_P11.v.f_L37, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=P11/S54/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A40[0].f_L38, 2); memcpy(&af_w, &af_wl_P11.v.f_A40[0].f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[0] path=P11/S54/A40[0]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A40[1].f_L38, 2); memcpy(&af_w, &af_wl_P11.v.f_A40[1].f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[1] path=P11/S54/A40[1]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A40[2].f_L38, 2); memcpy(&af_w, &af_wl_P11.v.f_A40[2].f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[2] path=P11/S54/A40[2]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A40[3].f_L38, 2); memcpy(&af_w, &af_wl_P11.v.f_A40[3].f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[3] path=P11/S54/A40[3]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_L41, 4); memcpy(&af_w, &af_wl_P11.v.f_S53.f_L41, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=P11/S54/S53/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A43[0], 1); memcpy(&af_w, &af_wl_P11.v.f_S53.f_S52.f_A43[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[0] path=P11/S54/S53/S52/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A45[0], 8); memcpy(&af_w, &af_wl_P11.v.f_S53.f_S52.f_A45[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[0] path=P11/S54/S53/S52/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A45[1], 8); memcpy(&af_w, &af_wl_P11.v.f_S53.f_S52.f_A45[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[1] path=P11/S54/S53/S52/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A47[0], 1); memcpy(&af_w, &af_wl_P11.v.f_S53.f_S52.f_A47[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0] path=P11/S54/S53/S52/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A49[0], 1); memcpy(&af_w, &af_wl_P11.v.f_S53.f_S52.f_A49[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0] path=P11/S54/S53/S52/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S53.f_S52.f_A51[0], 4); memcpy(&af_w, &af_wl_P11.v.f_S53.f_S52.f_A51[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50[0] path=P11/S54/S53/S52/A51[0]/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 1); memcpy(&af_w, &af_wp_P0.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L1, 4); memcpy(&af_w, &af_wp_P1.v.f_L1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L2, 1); memcpy(&af_w, &af_wp_P1.v.f_L2, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P1/S4/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L3, 1); memcpy(&af_w, &af_wp_P1.v.f_L3, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P1/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 1); memcpy(&af_w, &af_wp_P2.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P2/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v, 8); memcpy(&af_w, &af_wp_P3.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=preserve-closure:P3/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L7, 4); memcpy(&af_w, &af_wp_P4.v.f_L7, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P4/S12/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L8, 4); memcpy(&af_w, &af_wp_P4.v.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P4/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A10[0], 2); memcpy(&af_w, &af_wp_P4.v.f_A10[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=preserve-closure:P4/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A10[1], 2); memcpy(&af_w, &af_wp_P4.v.f_A10[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=preserve-closure:P4/S12/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L11, 1); memcpy(&af_w, &af_wp_P4.v.f_L11, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P4/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v, 4); memcpy(&af_w, &af_wp_P5.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P5/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v, 4); memcpy(&af_w, &af_wp_P6.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P6/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A16[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A16[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[0] path=preserve-closure:P7/S24/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A16[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A16[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[1] path=preserve-closure:P7/S24/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A16[2], 4); memcpy(&af_w, &af_wp_P7.v.f_A16[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[2] path=preserve-closure:P7/S24/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_L17, 2); memcpy(&af_w, &af_wp_P7.v.f_L17, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P7/S24/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A23[0].f_L18, 4); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_L18, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=preserve-closure:P7/S24/A23[0]/S22/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A23[0].f_L19, 1); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_L19, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=preserve-closure:P7/S24/A23[0]/S22/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A23[0].f_A21[0], 8); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_A21[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0][0] path=preserve-closure:P7/S24/A23[0]/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A23[0].f_A21[1], 8); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_A21[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0][1] path=preserve-closure:P7/S24/A23[0]/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A23[0].f_A21[2], 8); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_A21[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0][2] path=preserve-closure:P7/S24/A23[0]/S22/A21[2]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A23[0].f_A21[3], 8); memcpy(&af_w, &af_wp_P7.v.f_A23[0].f_A21[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0][3] path=preserve-closure:P7/S24/A23[0]/S22/A21[3]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v, 4); memcpy(&af_w, &af_wp_P8.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P8/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_L26, 4); memcpy(&af_w, &af_wp_P9.v.f_L26, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P9/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A28[0], 1); memcpy(&af_w, &af_wp_P9.v.f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0] path=preserve-closure:P9/S30/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A28[1], 1); memcpy(&af_w, &af_wp_P9.v.f_A28[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[1] path=preserve-closure:P9/S30/A28[1]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_L29, 2); memcpy(&af_w, &af_wp_P9.v.f_L29, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P9/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v, 1); memcpy(&af_w, &af_wp_P10.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=preserve-closure:P10/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S34.f_A33[0], 4); memcpy(&af_w, &af_wp_P11.v.f_S34.f_A33[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0] path=preserve-closure:P11/S54/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S34.f_A33[1], 4); memcpy(&af_w, &af_wp_P11.v.f_S34.f_A33[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[1] path=preserve-closure:P11/S54/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S34.f_A33[2], 4); memcpy(&af_w, &af_wp_P11.v.f_S34.f_A33[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[2] path=preserve-closure:P11/S54/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S34.f_A33[3], 4); memcpy(&af_w, &af_wp_P11.v.f_S34.f_A33[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[3] path=preserve-closure:P11/S54/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_A36[0], 8); memcpy(&af_w, &af_wp_P11.v.f_A36[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[0] path=preserve-closure:P11/S54/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_L37, 8); memcpy(&af_w, &af_wp_P11.v.f_L37, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=preserve-closure:P11/S54/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_A40[0].f_L38, 2); memcpy(&af_w, &af_wp_P11.v.f_A40[0].f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[0] path=preserve-closure:P11/S54/A40[0]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_A40[1].f_L38, 2); memcpy(&af_w, &af_wp_P11.v.f_A40[1].f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[1] path=preserve-closure:P11/S54/A40[1]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_A40[2].f_L38, 2); memcpy(&af_w, &af_wp_P11.v.f_A40[2].f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[2] path=preserve-closure:P11/S54/A40[2]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_A40[3].f_L38, 2); memcpy(&af_w, &af_wp_P11.v.f_A40[3].f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[3] path=preserve-closure:P11/S54/A40[3]/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S53.f_L41, 4); memcpy(&af_w, &af_wp_P11.v.f_S53.f_L41, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=preserve-closure:P11/S54/S53/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S53.f_S52.f_A43[0], 1); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A43[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[0] path=preserve-closure:P11/S54/S53/S52/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S53.f_S52.f_A45[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A45[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[0] path=preserve-closure:P11/S54/S53/S52/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S53.f_S52.f_A45[1], 8); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A45[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[1] path=preserve-closure:P11/S54/S53/S52/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S53.f_S52.f_A47[0], 1); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A47[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0] path=preserve-closure:P11/S54/S53/S52/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S53.f_S52.f_A49[0], 1); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A49[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0] path=preserve-closure:P11/S54/S53/S52/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S53.f_S52.f_A51[0], 4); memcpy(&af_w, &af_wp_P11.v.f_S53.f_S52.f_A51[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50[0] path=preserve-closure:P11/S54/S53/S52/A51[0]/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v, 8); memcpy(&af_w, &af_exp, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L55 path=RET/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 8); memcpy(&af_w, &af_rc_cl.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L55 path=cross:RET/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
