/* AUTO-GENERATED two-direction oracle worker for case r777-017. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;
extern af_arg_P2_t af_obs_P2;
extern af_arg_P3_t af_obs_P3;
extern af_arg_P4_t af_obs_P4;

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

static ffi_type *af_ffi_S1_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S1 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S1_el };

static ffi_type *af_ffi_S10_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_sint8,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S10 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S10_el };

static ffi_type *af_ffi_S16_el[] = {
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S16 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S16_el };

static ffi_type *af_ffi_S18_el[] = {
    &af_ffi_S10,
    &af_ffi_S10,
    &af_ffi_S16,
    NULL
};
static ffi_type af_ffi_S18 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S18_el };

static ffi_type *af_ffi_S27_el[] = {
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S27 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S27_el };

static ffi_type *af_ffi_S32_el[] = {
    &af_ffi_S27,
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_double,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S32 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S32_el };

static ffi_type *af_ffi_S33_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_uint64,
    &af_ffi_S32,
    NULL
};
static ffi_type af_ffi_S33 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S33_el };

static ffi_type *af_ffi_S39_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S39 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S39_el };

static ffi_type *af_ffi_S44_el[] = {
    &af_ffi_S39,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S44 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S44_el };

static ffi_type *af_ffi_S49_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S49 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S49_el };

static ffi_type *af_ffi_S52_el[] = {
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S52 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S52_el };

static ffi_type *af_ffi_S53_el[] = {
    &ffi_type_float,
    &af_ffi_S44,
    &af_ffi_S49,
    &ffi_type_double,
    &af_ffi_S52,
    NULL
};
static ffi_type af_ffi_S53 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S53_el };

static ffi_type *af_ffi_S64_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S64 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S64_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S1, af_off);
        printf("FL S1 %zu %u\n", (size_t)af_ffi_S1.size, (unsigned)af_ffi_S1.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S1.elements[af_i] != NULL) {
                printf("FO S1 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S1 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S18, af_off);
        printf("FL S18 %zu %u\n", (size_t)af_ffi_S18.size, (unsigned)af_ffi_S18.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S18.elements[af_i] != NULL) {
                printf("FO S18 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S18 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S10, af_off);
        printf("FL S10 %zu %u\n", (size_t)af_ffi_S10.size, (unsigned)af_ffi_S10.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S10.elements[af_i] != NULL) {
                printf("FO S10 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S10 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S16, af_off);
        printf("FL S16 %zu %u\n", (size_t)af_ffi_S16.size, (unsigned)af_ffi_S16.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S16.elements[af_i] != NULL) {
                printf("FO S16 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S16 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S33, af_off);
        printf("FL S33 %zu %u\n", (size_t)af_ffi_S33.size, (unsigned)af_ffi_S33.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S33.elements[af_i] != NULL) {
                printf("FO S33 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S33 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S32, af_off);
        printf("FL S32 %zu %u\n", (size_t)af_ffi_S32.size, (unsigned)af_ffi_S32.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S32.elements[af_i] != NULL) {
                printf("FO S32 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S32 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S27, af_off);
        printf("FL S27 %zu %u\n", (size_t)af_ffi_S27.size, (unsigned)af_ffi_S27.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S27.elements[af_i] != NULL) {
                printf("FO S27 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S27 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S44, af_off);
        printf("FL S44 %zu %u\n", (size_t)af_ffi_S44.size, (unsigned)af_ffi_S44.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S44.elements[af_i] != NULL) {
                printf("FO S44 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S44 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S49, af_off);
        printf("FL S49 %zu %u\n", (size_t)af_ffi_S49.size, (unsigned)af_ffi_S49.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S49.elements[af_i] != NULL) {
                printf("FO S49 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S49 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S64, af_off);
        printf("FL S64 %zu %u\n", (size_t)af_ffi_S64.size, (unsigned)af_ffi_S64.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S64.elements[af_i] != NULL) {
                printf("FO S64 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S64 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4) {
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

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L0, &af_b, 4); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_A11[0].f_A3[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A11[0].f_A3[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A11[0].f_A3[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A11[0].f_A3[3], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_A11[0].f_L4, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A11[0].f_L5, &af_b, 1); }
    { uint64_t af_b = 0x0000000043800000ULL; memcpy(&(*dst).f_A11[0].f_A7[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000042c80000ULL; memcpy(&(*dst).f_A11[0].f_A7[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_A11[0].f_A7[2], &af_b, 4); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_A11[0].f_A9[0], &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_A11[1].f_A3[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A11[1].f_A3[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_A11[1].f_A3[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_A11[1].f_A3[3], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_A11[1].f_L4, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A11[1].f_L5, &af_b, 1); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_A11[1].f_A7[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000042010000ULL; memcpy(&(*dst).f_A11[1].f_A7[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000041420000ULL; memcpy(&(*dst).f_A11[1].f_A7[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_A11[1].f_A9[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A17[0].f_L12, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_A17[0].f_L13, &af_b, 2); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A17[0].f_A15[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A17[0].f_A15[1], &af_b, 4); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A21[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A21[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A23[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A23[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_A23[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_A23[3], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L24, &af_b, 4); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_L25, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S32.f_S27.f_L26, &af_b, 2); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_S32.f_L28, &af_b, 4); }
    { uint64_t af_b = 0x0000000042000000ULL; memcpy(&(*dst).f_S32.f_L29, &af_b, 4); }
    { uint64_t af_b = 0xbfe0000000000000ULL; memcpy(&(*dst).f_S32.f_L30, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_S32.f_L31, &af_b, 2); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000042c80000ULL; memcpy(&(*dst).f_L34, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_S44.f_S39.f_A36[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S44.f_S39.f_A36[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_S44.f_S39.f_A38[0], &af_b, 1); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S44.f_L40, &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S44.f_A42[0], &af_b, 8); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_S44.f_A42[1], &af_b, 8); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_S44.f_A42[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_S44.f_L43, &af_b, 4); }
    { uint64_t af_b = 0x4004000000000000ULL; memcpy(&(*dst).f_S49.f_A46[0], &af_b, 8); }
    { uint64_t af_b = 0xc008000000000000ULL; memcpy(&(*dst).f_S49.f_A46[1], &af_b, 8); }
    { uint64_t af_b = 0xc008000000000000ULL; memcpy(&(*dst).f_S49.f_A46[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_S49.f_L47, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S49.f_L48, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L50, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S52.f_L51, &af_b, 1); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4);
}

static void af_closure_cb(ffi_cif *cif, void *out, void **args, void *ctx) {
    (void)cif; (void)ctx;
    af_arg_P0_t l_P0;
    af_arg_P1_t l_P1;
    af_arg_P2_t l_P2;
    af_arg_P3_t l_P3;
    af_arg_P4_t l_P4;
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    memcpy(&l_P2, args[2], sizeof(l_P2));
    memcpy(&l_P3, args[3], sizeof(l_P3));
    memcpy(&l_P4, args[4], sizeof(l_P4));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r777-017\n");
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
    struct af_rc_w { uint64_t g0; af_R_t v; uint64_t g1; };
    static struct af_rc_w af_rc_call, af_rc_cl;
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
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_S1;
    af_argtypes[1] = &af_ffi_S18;
    af_argtypes[2] = &ffi_type_uint64;
    af_argtypes[3] = &af_ffi_S33;
    af_argtypes[4] = &af_ffi_S53;
    af_argtypes[5] = NULL;
    ffi_type *af_rtype = &af_ffi_S64;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 5, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_vals[2] = &af_wc_P2.v;
    af_vals[3] = &af_wc_P3.v;
    af_vals[4] = &af_wc_P4.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A55[0], 8); memcpy(&af_w, &af_exp.f_A55[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L54[0] path=RET/S64/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A55[1], 8); memcpy(&af_w, &af_exp.f_A55[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L54[1] path=RET/S64/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A55[2], 8); memcpy(&af_w, &af_exp.f_A55[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L54[2] path=RET/S64/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A55[3], 8); memcpy(&af_w, &af_exp.f_A55[3], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L54[3] path=RET/S64/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A57[0], 8); memcpy(&af_w, &af_exp.f_A57[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L56[0] path=RET/S64/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A57[1], 8); memcpy(&af_w, &af_exp.f_A57[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L56[1] path=RET/S64/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L58, 8); memcpy(&af_w, &af_exp.f_L58, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L58 path=RET/S64/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L59, 8); memcpy(&af_w, &af_exp.f_L59, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L59 path=RET/S64/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A61[0], 4); memcpy(&af_w, &af_exp.f_A61[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L60[0] path=RET/S64/A61[0]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A61[1], 4); memcpy(&af_w, &af_exp.f_A61[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L60[1] path=RET/S64/A61[1]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A61[2], 4); memcpy(&af_w, &af_exp.f_A61[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L60[2] path=RET/S64/A61[2]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A61[3], 4); memcpy(&af_w, &af_exp.f_A61[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L60[3] path=RET/S64/A61[3]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A63[0], 4); memcpy(&af_w, &af_exp.f_A63[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L62[0] path=RET/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A63[1], 4); memcpy(&af_w, &af_exp.f_A63[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L62[1] path=RET/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A63[2], 4); memcpy(&af_w, &af_exp.f_A63[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L62[2] path=RET/S64/A63[2]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A63[3], 4); memcpy(&af_w, &af_exp.f_A63[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L62[3] path=RET/S64/A63[3]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    ffi_call(&af_cif, FFI_FN(af_native_fn), &af_rc_call.v, af_vals);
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
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 4); memcpy(&af_w, &af_wc_P0.v.f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S1/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A3[0], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_A3[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0][0] path=P1/S18/A11[0]/S10/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A3[1], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_A3[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0][1] path=P1/S18/A11[0]/S10/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A3[2], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_A3[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0][2] path=P1/S18/A11[0]/S10/A3[2]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A3[3], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_A3[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0][3] path=P1/S18/A11[0]/S10/A3[3]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_L4, 4); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4[0] path=P1/S18/A11[0]/S10/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_L5, 1); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_L5, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P1/S18/A11[0]/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A7[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_A7[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0][0] path=P1/S18/A11[0]/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A7[1], 4); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_A7[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0][1] path=P1/S18/A11[0]/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A7[2], 4); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_A7[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0][2] path=P1/S18/A11[0]/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A9[0], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[0].f_A9[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0][0] path=P1/S18/A11[0]/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A3[0], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_A3[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1][0] path=P1/S18/A11[1]/S10/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A3[1], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_A3[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1][1] path=P1/S18/A11[1]/S10/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A3[2], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_A3[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1][2] path=P1/S18/A11[1]/S10/A3[2]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A3[3], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_A3[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1][3] path=P1/S18/A11[1]/S10/A3[3]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_L4, 4); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4[1] path=P1/S18/A11[1]/S10/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_L5, 1); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_L5, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=P1/S18/A11[1]/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A7[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_A7[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1][0] path=P1/S18/A11[1]/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A7[1], 4); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_A7[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1][1] path=P1/S18/A11[1]/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A7[2], 4); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_A7[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1][2] path=P1/S18/A11[1]/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A9[0], 2); memcpy(&af_w, &af_wc_P1.v.f_A11[1].f_A9[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[1][0] path=P1/S18/A11[1]/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_L12, 4); memcpy(&af_w, &af_wc_P1.v.f_A17[0].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0] path=P1/S18/A17[0]/S16/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_L13, 2); memcpy(&af_w, &af_wc_P1.v.f_A17[0].f_L13, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=P1/S18/A17[0]/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_A15[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A17[0].f_A15[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][0] path=P1/S18/A17[0]/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_A15[1], 4); memcpy(&af_w, &af_wc_P1.v.f_A17[0].f_A15[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][1] path=P1/S18/A17[0]/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 8); memcpy(&af_w, &af_wc_P2.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=P2/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A21[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A21[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0] path=P3/S33/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A21[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A21[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[1] path=P3/S33/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A23[0], 2); memcpy(&af_w, &af_wc_P3.v.f_A23[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=P3/S33/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A23[1], 2); memcpy(&af_w, &af_wc_P3.v.f_A23[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[1] path=P3/S33/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A23[2], 2); memcpy(&af_w, &af_wc_P3.v.f_A23[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[2] path=P3/S33/A23[2]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A23[3], 2); memcpy(&af_w, &af_wc_P3.v.f_A23[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[3] path=P3/S33/A23[3]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L24, 4); memcpy(&af_w, &af_wc_P3.v.f_L24, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=P3/S33/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L25, 8); memcpy(&af_w, &af_wc_P3.v.f_L25, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P3/S33/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_S27.f_L26, 2); memcpy(&af_w, &af_wc_P3.v.f_S32.f_S27.f_L26, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P3/S33/S32/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_L28, 4); memcpy(&af_w, &af_wc_P3.v.f_S32.f_L28, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=P3/S33/S32/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_L29, 4); memcpy(&af_w, &af_wc_P3.v.f_S32.f_L29, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P3/S33/S32/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_L30, 8); memcpy(&af_w, &af_wc_P3.v.f_S32.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=P3/S33/S32/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_L31, 2); memcpy(&af_w, &af_wc_P3.v.f_S32.f_L31, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=P3/S33/S32/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L34, 4); memcpy(&af_w, &af_wc_P4.v.f_L34, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=P4/S53/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_S39.f_A36[0], 2); memcpy(&af_w, &af_wc_P4.v.f_S44.f_S39.f_A36[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[0] path=P4/S53/S44/S39/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_S39.f_A36[1], 2); memcpy(&af_w, &af_wc_P4.v.f_S44.f_S39.f_A36[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[1] path=P4/S53/S44/S39/A36[1]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_S39.f_A38[0], 1); memcpy(&af_w, &af_wc_P4.v.f_S44.f_S39.f_A38[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=P4/S53/S44/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_L40, 8); memcpy(&af_w, &af_wc_P4.v.f_S44.f_L40, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40 path=P4/S53/S44/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_A42[0], 8); memcpy(&af_w, &af_wc_P4.v.f_S44.f_A42[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[0] path=P4/S53/S44/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_A42[1], 8); memcpy(&af_w, &af_wc_P4.v.f_S44.f_A42[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[1] path=P4/S53/S44/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_A42[2], 8); memcpy(&af_w, &af_wc_P4.v.f_S44.f_A42[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[2] path=P4/S53/S44/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_L43, 4); memcpy(&af_w, &af_wc_P4.v.f_S44.f_L43, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=P4/S53/S44/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_A46[0], 8); memcpy(&af_w, &af_wc_P4.v.f_S49.f_A46[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0] path=P4/S53/S49/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_A46[1], 8); memcpy(&af_w, &af_wc_P4.v.f_S49.f_A46[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[1] path=P4/S53/S49/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_A46[2], 8); memcpy(&af_w, &af_wc_P4.v.f_S49.f_A46[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[2] path=P4/S53/S49/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_L47, 4); memcpy(&af_w, &af_wc_P4.v.f_S49.f_L47, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=P4/S53/S49/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_L48, 1); memcpy(&af_w, &af_wc_P4.v.f_S49.f_L48, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=P4/S53/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L50, 8); memcpy(&af_w, &af_wc_P4.v.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=P4/S53/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S52.f_L51, 1); memcpy(&af_w, &af_wc_P4.v.f_S52.f_L51, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=P4/S53/S52/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S1/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_A3[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A3[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0][0] path=preserve:P1/S18/A11[0]/S10/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_A3[1], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A3[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0][1] path=preserve:P1/S18/A11[0]/S10/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_A3[2], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A3[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0][2] path=preserve:P1/S18/A11[0]/S10/A3[2]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_A3[3], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A3[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0][3] path=preserve:P1/S18/A11[0]/S10/A3[3]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_L4, 4); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4[0] path=preserve:P1/S18/A11[0]/S10/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_L5, 1); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_L5, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P1/S18/A11[0]/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_A7[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A7[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0][0] path=preserve:P1/S18/A11[0]/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_A7[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A7[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0][1] path=preserve:P1/S18/A11[0]/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_A7[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A7[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0][2] path=preserve:P1/S18/A11[0]/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[0].f_A9[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A9[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0][0] path=preserve:P1/S18/A11[0]/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_A3[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A3[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1][0] path=preserve:P1/S18/A11[1]/S10/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_A3[1], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A3[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1][1] path=preserve:P1/S18/A11[1]/S10/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_A3[2], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A3[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1][2] path=preserve:P1/S18/A11[1]/S10/A3[2]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_A3[3], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A3[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1][3] path=preserve:P1/S18/A11[1]/S10/A3[3]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_L4, 4); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4[1] path=preserve:P1/S18/A11[1]/S10/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_L5, 1); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_L5, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=preserve:P1/S18/A11[1]/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_A7[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A7[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1][0] path=preserve:P1/S18/A11[1]/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_A7[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A7[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1][1] path=preserve:P1/S18/A11[1]/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_A7[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A7[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1][2] path=preserve:P1/S18/A11[1]/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A11[1].f_A9[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A9[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[1][0] path=preserve:P1/S18/A11[1]/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[0].f_L12, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0] path=preserve:P1/S18/A17[0]/S16/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[0].f_L13, 2); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_L13, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=preserve:P1/S18/A17[0]/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[0].f_A15[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_A15[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][0] path=preserve:P1/S18/A17[0]/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[0].f_A15[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_A15[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][1] path=preserve:P1/S18/A17[0]/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 8); memcpy(&af_w, &af_wp_P2.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=preserve:P2/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A21[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A21[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0] path=preserve:P3/S33/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A21[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A21[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[1] path=preserve:P3/S33/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A23[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A23[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=preserve:P3/S33/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A23[1], 2); memcpy(&af_w, &af_wp_P3.v.f_A23[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[1] path=preserve:P3/S33/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A23[2], 2); memcpy(&af_w, &af_wp_P3.v.f_A23[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[2] path=preserve:P3/S33/A23[2]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A23[3], 2); memcpy(&af_w, &af_wp_P3.v.f_A23[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[3] path=preserve:P3/S33/A23[3]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L24, 4); memcpy(&af_w, &af_wp_P3.v.f_L24, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=preserve:P3/S33/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L25, 8); memcpy(&af_w, &af_wp_P3.v.f_L25, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P3/S33/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S32.f_S27.f_L26, 2); memcpy(&af_w, &af_wp_P3.v.f_S32.f_S27.f_L26, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P3/S33/S32/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S32.f_L28, 4); memcpy(&af_w, &af_wp_P3.v.f_S32.f_L28, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=preserve:P3/S33/S32/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S32.f_L29, 4); memcpy(&af_w, &af_wp_P3.v.f_S32.f_L29, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P3/S33/S32/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S32.f_L30, 8); memcpy(&af_w, &af_wp_P3.v.f_S32.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=preserve:P3/S33/S32/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S32.f_L31, 2); memcpy(&af_w, &af_wp_P3.v.f_S32.f_L31, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=preserve:P3/S33/S32/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L34, 4); memcpy(&af_w, &af_wp_P4.v.f_L34, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=preserve:P4/S53/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S44.f_S39.f_A36[0], 2); memcpy(&af_w, &af_wp_P4.v.f_S44.f_S39.f_A36[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[0] path=preserve:P4/S53/S44/S39/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S44.f_S39.f_A36[1], 2); memcpy(&af_w, &af_wp_P4.v.f_S44.f_S39.f_A36[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[1] path=preserve:P4/S53/S44/S39/A36[1]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S44.f_S39.f_A38[0], 1); memcpy(&af_w, &af_wp_P4.v.f_S44.f_S39.f_A38[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=preserve:P4/S53/S44/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S44.f_L40, 8); memcpy(&af_w, &af_wp_P4.v.f_S44.f_L40, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40 path=preserve:P4/S53/S44/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S44.f_A42[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S44.f_A42[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[0] path=preserve:P4/S53/S44/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S44.f_A42[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S44.f_A42[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[1] path=preserve:P4/S53/S44/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S44.f_A42[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S44.f_A42[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[2] path=preserve:P4/S53/S44/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S44.f_L43, 4); memcpy(&af_w, &af_wp_P4.v.f_S44.f_L43, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=preserve:P4/S53/S44/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S49.f_A46[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S49.f_A46[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0] path=preserve:P4/S53/S49/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S49.f_A46[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S49.f_A46[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[1] path=preserve:P4/S53/S49/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S49.f_A46[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S49.f_A46[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[2] path=preserve:P4/S53/S49/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S49.f_L47, 4); memcpy(&af_w, &af_wp_P4.v.f_S49.f_L47, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=preserve:P4/S53/S49/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S49.f_L48, 1); memcpy(&af_w, &af_wp_P4.v.f_S49.f_L48, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=preserve:P4/S53/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L50, 8); memcpy(&af_w, &af_wp_P4.v.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=preserve:P4/S53/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S52.f_L51, 1); memcpy(&af_w, &af_wp_P4.v.f_S52.f_L51, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=preserve:P4/S53/S52/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[0], 8); memcpy(&af_w, &af_exp.f_A55[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L54[0] path=RET/S64/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[1], 8); memcpy(&af_w, &af_exp.f_A55[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L54[1] path=RET/S64/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[2], 8); memcpy(&af_w, &af_exp.f_A55[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L54[2] path=RET/S64/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[3], 8); memcpy(&af_w, &af_exp.f_A55[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L54[3] path=RET/S64/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A57[0], 8); memcpy(&af_w, &af_exp.f_A57[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L56[0] path=RET/S64/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A57[1], 8); memcpy(&af_w, &af_exp.f_A57[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L56[1] path=RET/S64/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L58, 8); memcpy(&af_w, &af_exp.f_L58, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L58 path=RET/S64/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L59, 8); memcpy(&af_w, &af_exp.f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L59 path=RET/S64/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A61[0], 4); memcpy(&af_w, &af_exp.f_A61[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L60[0] path=RET/S64/A61[0]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A61[1], 4); memcpy(&af_w, &af_exp.f_A61[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L60[1] path=RET/S64/A61[1]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A61[2], 4); memcpy(&af_w, &af_exp.f_A61[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L60[2] path=RET/S64/A61[2]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A61[3], 4); memcpy(&af_w, &af_exp.f_A61[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L60[3] path=RET/S64/A61[3]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A63[0], 4); memcpy(&af_w, &af_exp.f_A63[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L62[0] path=RET/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A63[1], 4); memcpy(&af_w, &af_exp.f_A63[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L62[1] path=RET/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A63[2], 4); memcpy(&af_w, &af_exp.f_A63[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L62[2] path=RET/S64/A63[2]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A63[3], 4); memcpy(&af_w, &af_exp.f_A63[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L62[3] path=RET/S64/A63[3]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v);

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
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 4); memcpy(&af_w, &af_wl_P0.v.f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S1/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A3[0], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_A3[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0][0] path=P1/S18/A11[0]/S10/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A3[1], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_A3[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0][1] path=P1/S18/A11[0]/S10/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A3[2], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_A3[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0][2] path=P1/S18/A11[0]/S10/A3[2]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A3[3], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_A3[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0][3] path=P1/S18/A11[0]/S10/A3[3]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_L4, 4); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4[0] path=P1/S18/A11[0]/S10/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_L5, 1); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_L5, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P1/S18/A11[0]/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A7[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_A7[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0][0] path=P1/S18/A11[0]/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A7[1], 4); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_A7[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0][1] path=P1/S18/A11[0]/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A7[2], 4); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_A7[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0][2] path=P1/S18/A11[0]/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[0].f_A9[0], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[0].f_A9[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0][0] path=P1/S18/A11[0]/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A3[0], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_A3[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1][0] path=P1/S18/A11[1]/S10/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A3[1], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_A3[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1][1] path=P1/S18/A11[1]/S10/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A3[2], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_A3[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1][2] path=P1/S18/A11[1]/S10/A3[2]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A3[3], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_A3[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1][3] path=P1/S18/A11[1]/S10/A3[3]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_L4, 4); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4[1] path=P1/S18/A11[1]/S10/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_L5, 1); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_L5, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=P1/S18/A11[1]/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A7[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_A7[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1][0] path=P1/S18/A11[1]/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A7[1], 4); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_A7[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1][1] path=P1/S18/A11[1]/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A7[2], 4); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_A7[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1][2] path=P1/S18/A11[1]/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A11[1].f_A9[0], 2); memcpy(&af_w, &af_wl_P1.v.f_A11[1].f_A9[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[1][0] path=P1/S18/A11[1]/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_L12, 4); memcpy(&af_w, &af_wl_P1.v.f_A17[0].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0] path=P1/S18/A17[0]/S16/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_L13, 2); memcpy(&af_w, &af_wl_P1.v.f_A17[0].f_L13, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=P1/S18/A17[0]/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_A15[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A17[0].f_A15[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][0] path=P1/S18/A17[0]/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_A15[1], 4); memcpy(&af_w, &af_wl_P1.v.f_A17[0].f_A15[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][1] path=P1/S18/A17[0]/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 8); memcpy(&af_w, &af_wl_P2.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=P2/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A21[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A21[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0] path=P3/S33/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A21[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A21[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[1] path=P3/S33/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A23[0], 2); memcpy(&af_w, &af_wl_P3.v.f_A23[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=P3/S33/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A23[1], 2); memcpy(&af_w, &af_wl_P3.v.f_A23[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[1] path=P3/S33/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A23[2], 2); memcpy(&af_w, &af_wl_P3.v.f_A23[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[2] path=P3/S33/A23[2]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A23[3], 2); memcpy(&af_w, &af_wl_P3.v.f_A23[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[3] path=P3/S33/A23[3]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L24, 4); memcpy(&af_w, &af_wl_P3.v.f_L24, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=P3/S33/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L25, 8); memcpy(&af_w, &af_wl_P3.v.f_L25, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P3/S33/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_S27.f_L26, 2); memcpy(&af_w, &af_wl_P3.v.f_S32.f_S27.f_L26, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P3/S33/S32/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_L28, 4); memcpy(&af_w, &af_wl_P3.v.f_S32.f_L28, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=P3/S33/S32/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_L29, 4); memcpy(&af_w, &af_wl_P3.v.f_S32.f_L29, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P3/S33/S32/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_L30, 8); memcpy(&af_w, &af_wl_P3.v.f_S32.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=P3/S33/S32/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S32.f_L31, 2); memcpy(&af_w, &af_wl_P3.v.f_S32.f_L31, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=P3/S33/S32/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L34, 4); memcpy(&af_w, &af_wl_P4.v.f_L34, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=P4/S53/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_S39.f_A36[0], 2); memcpy(&af_w, &af_wl_P4.v.f_S44.f_S39.f_A36[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[0] path=P4/S53/S44/S39/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_S39.f_A36[1], 2); memcpy(&af_w, &af_wl_P4.v.f_S44.f_S39.f_A36[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[1] path=P4/S53/S44/S39/A36[1]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_S39.f_A38[0], 1); memcpy(&af_w, &af_wl_P4.v.f_S44.f_S39.f_A38[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=P4/S53/S44/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_L40, 8); memcpy(&af_w, &af_wl_P4.v.f_S44.f_L40, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40 path=P4/S53/S44/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_A42[0], 8); memcpy(&af_w, &af_wl_P4.v.f_S44.f_A42[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[0] path=P4/S53/S44/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_A42[1], 8); memcpy(&af_w, &af_wl_P4.v.f_S44.f_A42[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[1] path=P4/S53/S44/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_A42[2], 8); memcpy(&af_w, &af_wl_P4.v.f_S44.f_A42[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[2] path=P4/S53/S44/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S44.f_L43, 4); memcpy(&af_w, &af_wl_P4.v.f_S44.f_L43, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=P4/S53/S44/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_A46[0], 8); memcpy(&af_w, &af_wl_P4.v.f_S49.f_A46[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0] path=P4/S53/S49/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_A46[1], 8); memcpy(&af_w, &af_wl_P4.v.f_S49.f_A46[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[1] path=P4/S53/S49/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_A46[2], 8); memcpy(&af_w, &af_wl_P4.v.f_S49.f_A46[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[2] path=P4/S53/S49/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_L47, 4); memcpy(&af_w, &af_wl_P4.v.f_S49.f_L47, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=P4/S53/S49/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S49.f_L48, 1); memcpy(&af_w, &af_wl_P4.v.f_S49.f_L48, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=P4/S53/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L50, 8); memcpy(&af_w, &af_wl_P4.v.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=P4/S53/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S52.f_L51, 1); memcpy(&af_w, &af_wl_P4.v.f_S52.f_L51, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=P4/S53/S52/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S1/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_A3[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A3[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0][0] path=preserve-closure:P1/S18/A11[0]/S10/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_A3[1], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A3[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0][1] path=preserve-closure:P1/S18/A11[0]/S10/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_A3[2], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A3[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0][2] path=preserve-closure:P1/S18/A11[0]/S10/A3[2]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_A3[3], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A3[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0][3] path=preserve-closure:P1/S18/A11[0]/S10/A3[3]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_L4, 4); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4[0] path=preserve-closure:P1/S18/A11[0]/S10/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_L5, 1); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_L5, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P1/S18/A11[0]/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_A7[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A7[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0][0] path=preserve-closure:P1/S18/A11[0]/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_A7[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A7[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0][1] path=preserve-closure:P1/S18/A11[0]/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_A7[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A7[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0][2] path=preserve-closure:P1/S18/A11[0]/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[0].f_A9[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[0].f_A9[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0][0] path=preserve-closure:P1/S18/A11[0]/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_A3[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A3[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1][0] path=preserve-closure:P1/S18/A11[1]/S10/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_A3[1], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A3[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1][1] path=preserve-closure:P1/S18/A11[1]/S10/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_A3[2], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A3[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1][2] path=preserve-closure:P1/S18/A11[1]/S10/A3[2]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_A3[3], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A3[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1][3] path=preserve-closure:P1/S18/A11[1]/S10/A3[3]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_L4, 4); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4[1] path=preserve-closure:P1/S18/A11[1]/S10/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_L5, 1); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_L5, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=preserve-closure:P1/S18/A11[1]/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_A7[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A7[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1][0] path=preserve-closure:P1/S18/A11[1]/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_A7[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A7[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1][1] path=preserve-closure:P1/S18/A11[1]/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_A7[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A7[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1][2] path=preserve-closure:P1/S18/A11[1]/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A11[1].f_A9[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A11[1].f_A9[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[1][0] path=preserve-closure:P1/S18/A11[1]/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[0].f_L12, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0] path=preserve-closure:P1/S18/A17[0]/S16/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[0].f_L13, 2); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_L13, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=preserve-closure:P1/S18/A17[0]/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[0].f_A15[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_A15[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][0] path=preserve-closure:P1/S18/A17[0]/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[0].f_A15[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_A15[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][1] path=preserve-closure:P1/S18/A17[0]/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 8); memcpy(&af_w, &af_wp_P2.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=preserve-closure:P2/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A21[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A21[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0] path=preserve-closure:P3/S33/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A21[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A21[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[1] path=preserve-closure:P3/S33/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A23[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A23[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=preserve-closure:P3/S33/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A23[1], 2); memcpy(&af_w, &af_wp_P3.v.f_A23[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[1] path=preserve-closure:P3/S33/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A23[2], 2); memcpy(&af_w, &af_wp_P3.v.f_A23[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[2] path=preserve-closure:P3/S33/A23[2]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A23[3], 2); memcpy(&af_w, &af_wp_P3.v.f_A23[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[3] path=preserve-closure:P3/S33/A23[3]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L24, 4); memcpy(&af_w, &af_wp_P3.v.f_L24, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=preserve-closure:P3/S33/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L25, 8); memcpy(&af_w, &af_wp_P3.v.f_L25, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P3/S33/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S32.f_S27.f_L26, 2); memcpy(&af_w, &af_wp_P3.v.f_S32.f_S27.f_L26, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P3/S33/S32/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S32.f_L28, 4); memcpy(&af_w, &af_wp_P3.v.f_S32.f_L28, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=preserve-closure:P3/S33/S32/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S32.f_L29, 4); memcpy(&af_w, &af_wp_P3.v.f_S32.f_L29, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P3/S33/S32/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S32.f_L30, 8); memcpy(&af_w, &af_wp_P3.v.f_S32.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=preserve-closure:P3/S33/S32/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S32.f_L31, 2); memcpy(&af_w, &af_wp_P3.v.f_S32.f_L31, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=preserve-closure:P3/S33/S32/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L34, 4); memcpy(&af_w, &af_wp_P4.v.f_L34, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=preserve-closure:P4/S53/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S44.f_S39.f_A36[0], 2); memcpy(&af_w, &af_wp_P4.v.f_S44.f_S39.f_A36[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[0] path=preserve-closure:P4/S53/S44/S39/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S44.f_S39.f_A36[1], 2); memcpy(&af_w, &af_wp_P4.v.f_S44.f_S39.f_A36[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[1] path=preserve-closure:P4/S53/S44/S39/A36[1]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S44.f_S39.f_A38[0], 1); memcpy(&af_w, &af_wp_P4.v.f_S44.f_S39.f_A38[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=preserve-closure:P4/S53/S44/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S44.f_L40, 8); memcpy(&af_w, &af_wp_P4.v.f_S44.f_L40, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40 path=preserve-closure:P4/S53/S44/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S44.f_A42[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S44.f_A42[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[0] path=preserve-closure:P4/S53/S44/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S44.f_A42[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S44.f_A42[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[1] path=preserve-closure:P4/S53/S44/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S44.f_A42[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S44.f_A42[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[2] path=preserve-closure:P4/S53/S44/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S44.f_L43, 4); memcpy(&af_w, &af_wp_P4.v.f_S44.f_L43, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=preserve-closure:P4/S53/S44/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S49.f_A46[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S49.f_A46[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0] path=preserve-closure:P4/S53/S49/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S49.f_A46[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S49.f_A46[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[1] path=preserve-closure:P4/S53/S49/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S49.f_A46[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S49.f_A46[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[2] path=preserve-closure:P4/S53/S49/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S49.f_L47, 4); memcpy(&af_w, &af_wp_P4.v.f_S49.f_L47, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=preserve-closure:P4/S53/S49/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S49.f_L48, 1); memcpy(&af_w, &af_wp_P4.v.f_S49.f_L48, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=preserve-closure:P4/S53/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L50, 8); memcpy(&af_w, &af_wp_P4.v.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=preserve-closure:P4/S53/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S52.f_L51, 1); memcpy(&af_w, &af_wp_P4.v.f_S52.f_L51, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=preserve-closure:P4/S53/S52/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A55[0], 8); memcpy(&af_w, &af_exp.f_A55[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L54[0] path=RET/S64/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A55[1], 8); memcpy(&af_w, &af_exp.f_A55[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L54[1] path=RET/S64/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A55[2], 8); memcpy(&af_w, &af_exp.f_A55[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L54[2] path=RET/S64/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A55[3], 8); memcpy(&af_w, &af_exp.f_A55[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L54[3] path=RET/S64/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A57[0], 8); memcpy(&af_w, &af_exp.f_A57[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L56[0] path=RET/S64/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A57[1], 8); memcpy(&af_w, &af_exp.f_A57[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L56[1] path=RET/S64/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L58, 8); memcpy(&af_w, &af_exp.f_L58, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L58 path=RET/S64/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L59, 8); memcpy(&af_w, &af_exp.f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L59 path=RET/S64/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A61[0], 4); memcpy(&af_w, &af_exp.f_A61[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L60[0] path=RET/S64/A61[0]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A61[1], 4); memcpy(&af_w, &af_exp.f_A61[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L60[1] path=RET/S64/A61[1]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A61[2], 4); memcpy(&af_w, &af_exp.f_A61[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L60[2] path=RET/S64/A61[2]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A61[3], 4); memcpy(&af_w, &af_exp.f_A61[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L60[3] path=RET/S64/A61[3]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A63[0], 4); memcpy(&af_w, &af_exp.f_A63[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L62[0] path=RET/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A63[1], 4); memcpy(&af_w, &af_exp.f_A63[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L62[1] path=RET/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A63[2], 4); memcpy(&af_w, &af_exp.f_A63[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L62[2] path=RET/S64/A63[2]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A63[3], 4); memcpy(&af_w, &af_exp.f_A63[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L62[3] path=RET/S64/A63[3]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A55[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L54[0] path=cross:RET/S64/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A55[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L54[1] path=cross:RET/S64/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A55[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L54[2] path=cross:RET/S64/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[3], 8); memcpy(&af_w, &af_rc_cl.v.f_A55[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L54[3] path=cross:RET/S64/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A57[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A57[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L56[0] path=cross:RET/S64/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A57[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A57[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L56[1] path=cross:RET/S64/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L58, 8); memcpy(&af_w, &af_rc_cl.v.f_L58, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L58 path=cross:RET/S64/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L59, 8); memcpy(&af_w, &af_rc_cl.v.f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L59 path=cross:RET/S64/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A61[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A61[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L60[0] path=cross:RET/S64/A61[0]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A61[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A61[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L60[1] path=cross:RET/S64/A61[1]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A61[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A61[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L60[2] path=cross:RET/S64/A61[2]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A61[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A61[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L60[3] path=cross:RET/S64/A61[3]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A63[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A63[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L62[0] path=cross:RET/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A63[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A63[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L62[1] path=cross:RET/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A63[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A63[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L62[2] path=cross:RET/S64/A63[2]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A63[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A63[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L62[3] path=cross:RET/S64/A63[3]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
