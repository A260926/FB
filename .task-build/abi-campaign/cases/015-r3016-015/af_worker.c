/* AUTO-GENERATED two-direction oracle worker for case r3016-015. */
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

static ffi_type *af_ffi_S2_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S2 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S2_el };

static ffi_type *af_ffi_S7_el[] = {
    &af_ffi_S2,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_float,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S7 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S7_el };

static ffi_type *af_ffi_S14_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S14 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S14_el };

static ffi_type *af_ffi_S18_el[] = {
    &ffi_type_sint32,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S18 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S18_el };

static ffi_type *af_ffi_S19_el[] = {
    &af_ffi_S14,
    &af_ffi_S14,
    &af_ffi_S14,
    &af_ffi_S14,
    &af_ffi_S18,
    NULL
};
static ffi_type af_ffi_S19 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S19_el };

static ffi_type *af_ffi_S27_el[] = {
    &ffi_type_double,
    &ffi_type_uint16,
    &ffi_type_double,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S27 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S27_el };

static ffi_type *af_ffi_S30_el[] = {
    &af_ffi_S27,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S30 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S30_el };

static ffi_type *af_ffi_S39_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S39 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S39_el };

static ffi_type *af_ffi_S51_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S51 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S51_el };

static ffi_type *af_ffi_S52_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &af_ffi_S51,
    NULL
};
static ffi_type af_ffi_S52 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S52_el };

static ffi_type *af_ffi_S53_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &af_ffi_S39,
    &ffi_type_sint32,
    &af_ffi_S52,
    NULL
};
static ffi_type af_ffi_S53 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S53_el };

static ffi_type *af_ffi_S60_el[] = {
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S60 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S60_el };

static ffi_type *af_ffi_S65_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S65 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S65_el };

static ffi_type *af_ffi_S67_el[] = {
    &ffi_type_sint8,
    &af_ffi_S60,
    &af_ffi_S60,
    &ffi_type_double,
    &af_ffi_S65,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S67 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S67_el };

static ffi_type *af_ffi_S69_el[] = {
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S69 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S69_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S7, af_off);
        printf("FL S7 %zu %u\n", (size_t)af_ffi_S7.size, (unsigned)af_ffi_S7.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S7.elements[af_i] != NULL) {
                printf("FO S7 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S7 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S2, af_off);
        printf("FL S2 %zu %u\n", (size_t)af_ffi_S2.size, (unsigned)af_ffi_S2.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S2.elements[af_i] != NULL) {
                printf("FO S2 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S2 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S19, af_off);
        printf("FL S19 %zu %u\n", (size_t)af_ffi_S19.size, (unsigned)af_ffi_S19.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S19.elements[af_i] != NULL) {
                printf("FO S19 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S19 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S14, af_off);
        printf("FL S14 %zu %u\n", (size_t)af_ffi_S14.size, (unsigned)af_ffi_S14.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S14.elements[af_i] != NULL) {
                printf("FO S14 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S14 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S51, af_off);
        printf("FL S51 %zu %u\n", (size_t)af_ffi_S51.size, (unsigned)af_ffi_S51.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S51.elements[af_i] != NULL) {
                printf("FO S51 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S51 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S67, af_off);
        printf("FL S67 %zu %u\n", (size_t)af_ffi_S67.size, (unsigned)af_ffi_S67.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S67.elements[af_i] != NULL) {
                printf("FO S67 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S67 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S60, af_off);
        printf("FL S60 %zu %u\n", (size_t)af_ffi_S60.size, (unsigned)af_ffi_S60.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S60.elements[af_i] != NULL) {
                printf("FO S60 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S60 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S65, af_off);
        printf("FL S65 %zu %u\n", (size_t)af_ffi_S65.size, (unsigned)af_ffi_S65.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S65.elements[af_i] != NULL) {
                printf("FO S65 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S65 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S69, af_off);
        printf("FL S69 %zu %u\n", (size_t)af_ffi_S69.size, (unsigned)af_ffi_S69.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S69.elements[af_i] != NULL) {
                printf("FO S69 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S69 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
    af_R_t af_r;
    af_r = (int8_t)(p_P3.f_A15[3].f_A11[2]);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S2.f_L0, &af_b, 1); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_S2.f_L1, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_L3, &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_L4, &af_b, 2); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_L5, &af_b, 4); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_L6, &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0xc008000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x000000003e000000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A15[0].f_A11[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_A15[0].f_A11[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A15[0].f_A11[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A15[0].f_A13[0], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A15[0].f_A13[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A15[1].f_A11[0], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A15[1].f_A11[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A15[1].f_A11[2], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A15[1].f_A13[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A15[1].f_A13[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A15[2].f_A11[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A15[2].f_A11[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A15[2].f_A11[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A15[2].f_A13[0], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A15[2].f_A13[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A15[3].f_A11[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A15[3].f_A11[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_A15[3].f_A11[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A15[3].f_A13[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_A15[3].f_A13[1], &af_b, 1); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_S18.f_L16, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S18.f_L17, &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_S27.f_L22, &af_b, 8); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S27.f_L23, &af_b, 2); }
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_S27.f_A25[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S27.f_L26, &af_b, 4); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_A29[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_A29[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_A29[2], &af_b, 4); }
    { uint64_t af_b = 0x00000000c0400000ULL; memcpy(&(*dst).f_A29[3], &af_b, 4); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_A32[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003e000000ULL; memcpy(&(*dst).f_A32[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000042010000ULL; memcpy(&(*dst).f_A32[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_S39.f_L33, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_S39.f_L34, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S39.f_L35, &af_b, 1); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_S39.f_L36, &af_b, 8); }
    { uint64_t af_b = 0x000000003e800000ULL; memcpy(&(*dst).f_S39.f_A38[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000041fd0000ULL; memcpy(&(*dst).f_S39.f_A38[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_L40, &af_b, 4); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S52.f_L41, &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S52.f_L42, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S52.f_S51.f_A44[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S52.f_S51.f_A44[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S52.f_S51.f_A44[2], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S52.f_S51.f_A44[3], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S52.f_S51.f_A46[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S52.f_S51.f_A46[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S52.f_S51.f_A46[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_S52.f_S51.f_A46[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S52.f_S51.f_L47, &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S52.f_S51.f_L48, &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S52.f_S51.f_A50[0], &af_b, 4); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_L56, &af_b, 1); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_A61[0].f_L57, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A61[0].f_L58, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A61[0].f_L59, &af_b, 8); }
    { uint64_t af_b = 0x3fc0000000000000ULL; memcpy(&(*dst).f_A61[1].f_L57, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A61[1].f_L58, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A61[1].f_L59, &af_b, 8); }
    { uint64_t af_b = 0x4040200000000000ULL; memcpy(&(*dst).f_L62, &af_b, 8); }
    { uint64_t af_b = 0xbfe0000000000000ULL; memcpy(&(*dst).f_S65.f_A64[0], &af_b, 8); }
    { uint64_t af_b = 0x4040000000000000ULL; memcpy(&(*dst).f_S65.f_A64[1], &af_b, 8); }
    { uint64_t af_b = 0x4040200000000000ULL; memcpy(&(*dst).f_S65.f_A64[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_L66, &af_b, 8); }
}

static void af_load_P11(af_arg_P11_t *dst) {
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_L68, &af_b, 4); }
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
    printf("AFCASE r3016-015\n");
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
    af_argtypes[0] = &af_ffi_S7;
    af_argtypes[1] = &ffi_type_double;
    af_argtypes[2] = &ffi_type_float;
    af_argtypes[3] = &af_ffi_S19;
    af_argtypes[4] = &ffi_type_uint16;
    af_argtypes[5] = &ffi_type_sint8;
    af_argtypes[6] = &af_ffi_S30;
    af_argtypes[7] = &af_ffi_S53;
    af_argtypes[8] = &ffi_type_sint8;
    af_argtypes[9] = &ffi_type_sint32;
    af_argtypes[10] = &af_ffi_S67;
    af_argtypes[11] = &af_ffi_S69;
    af_argtypes[12] = NULL;
    ffi_type *af_rtype = &ffi_type_sint8;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir, 1); memcpy(&af_w, &af_exp, 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L70 path=RET/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S2.f_L0, 1); memcpy(&af_w, &af_wc_P0.v.f_S2.f_L0, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S7/S2/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S2.f_L1, 4); memcpy(&af_w, &af_wc_P0.v.f_S2.f_L1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P0/S7/S2/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L3, 2); memcpy(&af_w, &af_wc_P0.v.f_L3, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P0/S7/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L4, 2); memcpy(&af_w, &af_wc_P0.v.f_L4, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P0/S7/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L5, 4); memcpy(&af_w, &af_wc_P0.v.f_L5, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P0/S7/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L6, 8); memcpy(&af_w, &af_wc_P0.v.f_L6, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=P0/S7/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wc_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P1/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 4); memcpy(&af_w, &af_wc_P2.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=P2/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A11[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[0].f_A11[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0][0] path=P3/S19/A15[0]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A11[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[0].f_A11[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0][1] path=P3/S19/A15[0]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A11[2], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[0].f_A11[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0][2] path=P3/S19/A15[0]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A13[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[0].f_A13[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][0] path=P3/S19/A15[0]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A13[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[0].f_A13[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][1] path=P3/S19/A15[0]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A11[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[1].f_A11[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1][0] path=P3/S19/A15[1]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A11[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[1].f_A11[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1][1] path=P3/S19/A15[1]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A11[2], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[1].f_A11[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1][2] path=P3/S19/A15[1]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A13[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[1].f_A13[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1][0] path=P3/S19/A15[1]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A13[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[1].f_A13[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1][1] path=P3/S19/A15[1]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A11[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[2].f_A11[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2][0] path=P3/S19/A15[2]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A11[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[2].f_A11[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2][1] path=P3/S19/A15[2]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A11[2], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[2].f_A11[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2][2] path=P3/S19/A15[2]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A13[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[2].f_A13[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[2][0] path=P3/S19/A15[2]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A13[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[2].f_A13[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[2][1] path=P3/S19/A15[2]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A11[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[3].f_A11[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[3][0] path=P3/S19/A15[3]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A11[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[3].f_A11[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[3][1] path=P3/S19/A15[3]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A11[2], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[3].f_A11[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[3][2] path=P3/S19/A15[3]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A13[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[3].f_A13[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[3][0] path=P3/S19/A15[3]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A13[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A15[3].f_A13[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[3][1] path=P3/S19/A15[3]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S18.f_L16, 4); memcpy(&af_w, &af_wc_P3.v.f_S18.f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P3/S19/S18/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S18.f_L17, 8); memcpy(&af_w, &af_wc_P3.v.f_S18.f_L17, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P3/S19/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 2); memcpy(&af_w, &af_wc_P4.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=P4/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 1); memcpy(&af_w, &af_wc_P5.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P5/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S27.f_L22, 8); memcpy(&af_w, &af_wc_P6.v.f_S27.f_L22, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=P6/S30/S27/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S27.f_L23, 2); memcpy(&af_w, &af_wc_P6.v.f_S27.f_L23, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=P6/S30/S27/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S27.f_A25[0], 8); memcpy(&af_w, &af_wc_P6.v.f_S27.f_A25[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0] path=P6/S30/S27/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S27.f_L26, 4); memcpy(&af_w, &af_wc_P6.v.f_S27.f_L26, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P6/S30/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A29[0], 4); memcpy(&af_w, &af_wc_P6.v.f_A29[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=P6/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A29[1], 4); memcpy(&af_w, &af_wc_P6.v.f_A29[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=P6/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A29[2], 4); memcpy(&af_w, &af_wc_P6.v.f_A29[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=P6/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A29[3], 4); memcpy(&af_w, &af_wc_P6.v.f_A29[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[3] path=P6/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A32[0], 4); memcpy(&af_w, &af_wc_P7.v.f_A32[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[0] path=P7/S53/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A32[1], 4); memcpy(&af_w, &af_wc_P7.v.f_A32[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[1] path=P7/S53/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A32[2], 4); memcpy(&af_w, &af_wc_P7.v.f_A32[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[2] path=P7/S53/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_L33, 4); memcpy(&af_w, &af_wc_P7.v.f_S39.f_L33, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P7/S53/S39/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_L34, 1); memcpy(&af_w, &af_wc_P7.v.f_S39.f_L34, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=P7/S53/S39/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_L35, 1); memcpy(&af_w, &af_wc_P7.v.f_S39.f_L35, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P7/S53/S39/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_L36, 8); memcpy(&af_w, &af_wc_P7.v.f_S39.f_L36, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36 path=P7/S53/S39/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_A38[0], 4); memcpy(&af_w, &af_wc_P7.v.f_S39.f_A38[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=P7/S53/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_A38[1], 4); memcpy(&af_w, &af_wc_P7.v.f_S39.f_A38[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[1] path=P7/S53/S39/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L40, 4); memcpy(&af_w, &af_wc_P7.v.f_L40, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40 path=P7/S53/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_L41, 8); memcpy(&af_w, &af_wc_P7.v.f_S52.f_L41, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=P7/S53/S52/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_L42, 8); memcpy(&af_w, &af_wc_P7.v.f_S52.f_L42, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=P7/S53/S52/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A44[0], 1); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A44[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=P7/S53/S52/S51/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A44[1], 1); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A44[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[1] path=P7/S53/S52/S51/A44[1]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A44[2], 1); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A44[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[2] path=P7/S53/S52/S51/A44[2]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A44[3], 1); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A44[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[3] path=P7/S53/S52/S51/A44[3]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A46[0], 1); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A46[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0] path=P7/S53/S52/S51/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A46[1], 1); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A46[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[1] path=P7/S53/S52/S51/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A46[2], 1); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A46[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[2] path=P7/S53/S52/S51/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A46[3], 1); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A46[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[3] path=P7/S53/S52/S51/A46[3]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_L47, 4); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_L47, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=P7/S53/S52/S51/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_L48, 4); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=P7/S53/S52/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A50[0], 4); memcpy(&af_w, &af_wc_P7.v.f_S52.f_S51.f_A50[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[0] path=P7/S53/S52/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 1); memcpy(&af_w, &af_wc_P8.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54 path=P8/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 4); memcpy(&af_w, &af_wc_P9.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55 path=P9/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L56, 1); memcpy(&af_w, &af_wc_P10.v.f_L56, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=P10/S67/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[0].f_L57, 8); memcpy(&af_w, &af_wc_P10.v.f_A61[0].f_L57, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[0] path=P10/S67/A61[0]/S60/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[0].f_L58, 8); memcpy(&af_w, &af_wc_P10.v.f_A61[0].f_L58, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[0] path=P10/S67/A61[0]/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[0].f_L59, 8); memcpy(&af_w, &af_wc_P10.v.f_A61[0].f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[0] path=P10/S67/A61[0]/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[1].f_L57, 8); memcpy(&af_w, &af_wc_P10.v.f_A61[1].f_L57, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[1] path=P10/S67/A61[1]/S60/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[1].f_L58, 8); memcpy(&af_w, &af_wc_P10.v.f_A61[1].f_L58, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[1] path=P10/S67/A61[1]/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[1].f_L59, 8); memcpy(&af_w, &af_wc_P10.v.f_A61[1].f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[1] path=P10/S67/A61[1]/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L62, 8); memcpy(&af_w, &af_wc_P10.v.f_L62, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62 path=P10/S67/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S65.f_A64[0], 8); memcpy(&af_w, &af_wc_P10.v.f_S65.f_A64[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0] path=P10/S67/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S65.f_A64[1], 8); memcpy(&af_w, &af_wc_P10.v.f_S65.f_A64[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1] path=P10/S67/S65/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S65.f_A64[2], 8); memcpy(&af_w, &af_wc_P10.v.f_S65.f_A64[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[2] path=P10/S67/S65/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L66, 8); memcpy(&af_w, &af_wc_P10.v.f_L66, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66 path=P10/S67/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L68, 4); memcpy(&af_w, &af_wc_P11.v.f_L68, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L68 path=P11/S69/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S2.f_L0, 1); memcpy(&af_w, &af_wp_P0.v.f_S2.f_L0, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S7/S2/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S2.f_L1, 4); memcpy(&af_w, &af_wp_P0.v.f_S2.f_L1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P0/S7/S2/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L3, 2); memcpy(&af_w, &af_wp_P0.v.f_L3, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P0/S7/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L4, 2); memcpy(&af_w, &af_wp_P0.v.f_L4, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P0/S7/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L5, 4); memcpy(&af_w, &af_wp_P0.v.f_L5, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P0/S7/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L6, 8); memcpy(&af_w, &af_wp_P0.v.f_L6, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=preserve:P0/S7/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P1/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 4); memcpy(&af_w, &af_wp_P2.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=preserve:P2/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[0].f_A11[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A11[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0][0] path=preserve:P3/S19/A15[0]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[0].f_A11[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A11[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0][1] path=preserve:P3/S19/A15[0]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[0].f_A11[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A11[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0][2] path=preserve:P3/S19/A15[0]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[0].f_A13[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A13[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][0] path=preserve:P3/S19/A15[0]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[0].f_A13[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A13[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][1] path=preserve:P3/S19/A15[0]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[1].f_A11[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A11[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1][0] path=preserve:P3/S19/A15[1]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[1].f_A11[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A11[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1][1] path=preserve:P3/S19/A15[1]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[1].f_A11[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A11[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1][2] path=preserve:P3/S19/A15[1]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[1].f_A13[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A13[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1][0] path=preserve:P3/S19/A15[1]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[1].f_A13[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A13[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1][1] path=preserve:P3/S19/A15[1]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[2].f_A11[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A11[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2][0] path=preserve:P3/S19/A15[2]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[2].f_A11[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A11[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2][1] path=preserve:P3/S19/A15[2]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[2].f_A11[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A11[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2][2] path=preserve:P3/S19/A15[2]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[2].f_A13[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A13[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[2][0] path=preserve:P3/S19/A15[2]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[2].f_A13[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A13[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[2][1] path=preserve:P3/S19/A15[2]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[3].f_A11[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A11[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[3][0] path=preserve:P3/S19/A15[3]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[3].f_A11[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A11[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[3][1] path=preserve:P3/S19/A15[3]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[3].f_A11[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A11[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[3][2] path=preserve:P3/S19/A15[3]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[3].f_A13[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A13[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[3][0] path=preserve:P3/S19/A15[3]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A15[3].f_A13[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A13[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[3][1] path=preserve:P3/S19/A15[3]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S18.f_L16, 4); memcpy(&af_w, &af_wp_P3.v.f_S18.f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P3/S19/S18/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S18.f_L17, 8); memcpy(&af_w, &af_wp_P3.v.f_S18.f_L17, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P3/S19/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 2); memcpy(&af_w, &af_wp_P4.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=preserve:P4/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v, 1); memcpy(&af_w, &af_wp_P5.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P5/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S27.f_L22, 8); memcpy(&af_w, &af_wp_P6.v.f_S27.f_L22, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=preserve:P6/S30/S27/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S27.f_L23, 2); memcpy(&af_w, &af_wp_P6.v.f_S27.f_L23, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=preserve:P6/S30/S27/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S27.f_A25[0], 8); memcpy(&af_w, &af_wp_P6.v.f_S27.f_A25[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0] path=preserve:P6/S30/S27/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S27.f_L26, 4); memcpy(&af_w, &af_wp_P6.v.f_S27.f_L26, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P6/S30/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A29[0], 4); memcpy(&af_w, &af_wp_P6.v.f_A29[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=preserve:P6/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A29[1], 4); memcpy(&af_w, &af_wp_P6.v.f_A29[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=preserve:P6/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A29[2], 4); memcpy(&af_w, &af_wp_P6.v.f_A29[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=preserve:P6/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A29[3], 4); memcpy(&af_w, &af_wp_P6.v.f_A29[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[3] path=preserve:P6/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A32[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A32[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[0] path=preserve:P7/S53/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A32[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A32[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[1] path=preserve:P7/S53/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A32[2], 4); memcpy(&af_w, &af_wp_P7.v.f_A32[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[2] path=preserve:P7/S53/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S39.f_L33, 4); memcpy(&af_w, &af_wp_P7.v.f_S39.f_L33, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P7/S53/S39/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S39.f_L34, 1); memcpy(&af_w, &af_wp_P7.v.f_S39.f_L34, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=preserve:P7/S53/S39/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S39.f_L35, 1); memcpy(&af_w, &af_wp_P7.v.f_S39.f_L35, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P7/S53/S39/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S39.f_L36, 8); memcpy(&af_w, &af_wp_P7.v.f_S39.f_L36, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36 path=preserve:P7/S53/S39/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S39.f_A38[0], 4); memcpy(&af_w, &af_wp_P7.v.f_S39.f_A38[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=preserve:P7/S53/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S39.f_A38[1], 4); memcpy(&af_w, &af_wp_P7.v.f_S39.f_A38[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[1] path=preserve:P7/S53/S39/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_L40, 4); memcpy(&af_w, &af_wp_P7.v.f_L40, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40 path=preserve:P7/S53/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_L41, 8); memcpy(&af_w, &af_wp_P7.v.f_S52.f_L41, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=preserve:P7/S53/S52/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_L42, 8); memcpy(&af_w, &af_wp_P7.v.f_S52.f_L42, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=preserve:P7/S53/S52/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A44[0], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A44[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=preserve:P7/S53/S52/S51/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A44[1], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A44[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[1] path=preserve:P7/S53/S52/S51/A44[1]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A44[2], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A44[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[2] path=preserve:P7/S53/S52/S51/A44[2]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A44[3], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A44[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[3] path=preserve:P7/S53/S52/S51/A44[3]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A46[0], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A46[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0] path=preserve:P7/S53/S52/S51/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A46[1], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A46[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[1] path=preserve:P7/S53/S52/S51/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A46[2], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A46[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[2] path=preserve:P7/S53/S52/S51/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A46[3], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A46[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[3] path=preserve:P7/S53/S52/S51/A46[3]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_L47, 4); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_L47, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=preserve:P7/S53/S52/S51/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_L48, 4); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=preserve:P7/S53/S52/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S52.f_S51.f_A50[0], 4); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A50[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[0] path=preserve:P7/S53/S52/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v, 1); memcpy(&af_w, &af_wp_P8.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54 path=preserve:P8/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v, 4); memcpy(&af_w, &af_wp_P9.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55 path=preserve:P9/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L56, 1); memcpy(&af_w, &af_wp_P10.v.f_L56, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=preserve:P10/S67/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A61[0].f_L57, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[0].f_L57, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[0] path=preserve:P10/S67/A61[0]/S60/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A61[0].f_L58, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[0].f_L58, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[0] path=preserve:P10/S67/A61[0]/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A61[0].f_L59, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[0].f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[0] path=preserve:P10/S67/A61[0]/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A61[1].f_L57, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[1].f_L57, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[1] path=preserve:P10/S67/A61[1]/S60/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A61[1].f_L58, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[1].f_L58, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[1] path=preserve:P10/S67/A61[1]/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A61[1].f_L59, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[1].f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[1] path=preserve:P10/S67/A61[1]/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L62, 8); memcpy(&af_w, &af_wp_P10.v.f_L62, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62 path=preserve:P10/S67/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S65.f_A64[0], 8); memcpy(&af_w, &af_wp_P10.v.f_S65.f_A64[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0] path=preserve:P10/S67/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S65.f_A64[1], 8); memcpy(&af_w, &af_wp_P10.v.f_S65.f_A64[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1] path=preserve:P10/S67/S65/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S65.f_A64[2], 8); memcpy(&af_w, &af_wp_P10.v.f_S65.f_A64[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[2] path=preserve:P10/S67/S65/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L66, 8); memcpy(&af_w, &af_wp_P10.v.f_L66, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66 path=preserve:P10/S67/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_L68, 4); memcpy(&af_w, &af_wp_P11.v.f_L68, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L68 path=preserve:P11/S69/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 1); memcpy(&af_w, &af_exp, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L70 path=RET/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S2.f_L0, 1); memcpy(&af_w, &af_wl_P0.v.f_S2.f_L0, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S7/S2/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S2.f_L1, 4); memcpy(&af_w, &af_wl_P0.v.f_S2.f_L1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P0/S7/S2/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L3, 2); memcpy(&af_w, &af_wl_P0.v.f_L3, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P0/S7/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L4, 2); memcpy(&af_w, &af_wl_P0.v.f_L4, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P0/S7/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L5, 4); memcpy(&af_w, &af_wl_P0.v.f_L5, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P0/S7/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L6, 8); memcpy(&af_w, &af_wl_P0.v.f_L6, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=P0/S7/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wl_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P1/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 4); memcpy(&af_w, &af_wl_P2.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=P2/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A11[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[0].f_A11[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0][0] path=P3/S19/A15[0]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A11[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[0].f_A11[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0][1] path=P3/S19/A15[0]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A11[2], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[0].f_A11[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0][2] path=P3/S19/A15[0]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A13[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[0].f_A13[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][0] path=P3/S19/A15[0]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[0].f_A13[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[0].f_A13[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][1] path=P3/S19/A15[0]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A11[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[1].f_A11[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1][0] path=P3/S19/A15[1]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A11[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[1].f_A11[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1][1] path=P3/S19/A15[1]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A11[2], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[1].f_A11[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1][2] path=P3/S19/A15[1]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A13[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[1].f_A13[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1][0] path=P3/S19/A15[1]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[1].f_A13[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[1].f_A13[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1][1] path=P3/S19/A15[1]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A11[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[2].f_A11[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2][0] path=P3/S19/A15[2]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A11[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[2].f_A11[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2][1] path=P3/S19/A15[2]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A11[2], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[2].f_A11[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2][2] path=P3/S19/A15[2]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A13[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[2].f_A13[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[2][0] path=P3/S19/A15[2]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[2].f_A13[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[2].f_A13[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[2][1] path=P3/S19/A15[2]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A11[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[3].f_A11[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[3][0] path=P3/S19/A15[3]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A11[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[3].f_A11[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[3][1] path=P3/S19/A15[3]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A11[2], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[3].f_A11[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[3][2] path=P3/S19/A15[3]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A13[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[3].f_A13[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[3][0] path=P3/S19/A15[3]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A15[3].f_A13[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A15[3].f_A13[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[3][1] path=P3/S19/A15[3]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S18.f_L16, 4); memcpy(&af_w, &af_wl_P3.v.f_S18.f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P3/S19/S18/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S18.f_L17, 8); memcpy(&af_w, &af_wl_P3.v.f_S18.f_L17, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P3/S19/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 2); memcpy(&af_w, &af_wl_P4.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=P4/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 1); memcpy(&af_w, &af_wl_P5.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P5/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S27.f_L22, 8); memcpy(&af_w, &af_wl_P6.v.f_S27.f_L22, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=P6/S30/S27/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S27.f_L23, 2); memcpy(&af_w, &af_wl_P6.v.f_S27.f_L23, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=P6/S30/S27/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S27.f_A25[0], 8); memcpy(&af_w, &af_wl_P6.v.f_S27.f_A25[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0] path=P6/S30/S27/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S27.f_L26, 4); memcpy(&af_w, &af_wl_P6.v.f_S27.f_L26, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P6/S30/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A29[0], 4); memcpy(&af_w, &af_wl_P6.v.f_A29[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=P6/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A29[1], 4); memcpy(&af_w, &af_wl_P6.v.f_A29[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=P6/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A29[2], 4); memcpy(&af_w, &af_wl_P6.v.f_A29[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=P6/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A29[3], 4); memcpy(&af_w, &af_wl_P6.v.f_A29[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[3] path=P6/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A32[0], 4); memcpy(&af_w, &af_wl_P7.v.f_A32[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[0] path=P7/S53/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A32[1], 4); memcpy(&af_w, &af_wl_P7.v.f_A32[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[1] path=P7/S53/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A32[2], 4); memcpy(&af_w, &af_wl_P7.v.f_A32[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[2] path=P7/S53/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_L33, 4); memcpy(&af_w, &af_wl_P7.v.f_S39.f_L33, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P7/S53/S39/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_L34, 1); memcpy(&af_w, &af_wl_P7.v.f_S39.f_L34, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=P7/S53/S39/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_L35, 1); memcpy(&af_w, &af_wl_P7.v.f_S39.f_L35, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P7/S53/S39/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_L36, 8); memcpy(&af_w, &af_wl_P7.v.f_S39.f_L36, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36 path=P7/S53/S39/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_A38[0], 4); memcpy(&af_w, &af_wl_P7.v.f_S39.f_A38[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=P7/S53/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S39.f_A38[1], 4); memcpy(&af_w, &af_wl_P7.v.f_S39.f_A38[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[1] path=P7/S53/S39/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L40, 4); memcpy(&af_w, &af_wl_P7.v.f_L40, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40 path=P7/S53/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_L41, 8); memcpy(&af_w, &af_wl_P7.v.f_S52.f_L41, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=P7/S53/S52/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_L42, 8); memcpy(&af_w, &af_wl_P7.v.f_S52.f_L42, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=P7/S53/S52/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A44[0], 1); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A44[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=P7/S53/S52/S51/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A44[1], 1); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A44[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[1] path=P7/S53/S52/S51/A44[1]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A44[2], 1); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A44[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[2] path=P7/S53/S52/S51/A44[2]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A44[3], 1); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A44[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[3] path=P7/S53/S52/S51/A44[3]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A46[0], 1); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A46[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0] path=P7/S53/S52/S51/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A46[1], 1); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A46[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[1] path=P7/S53/S52/S51/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A46[2], 1); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A46[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[2] path=P7/S53/S52/S51/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A46[3], 1); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A46[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[3] path=P7/S53/S52/S51/A46[3]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_L47, 4); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_L47, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=P7/S53/S52/S51/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_L48, 4); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=P7/S53/S52/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S52.f_S51.f_A50[0], 4); memcpy(&af_w, &af_wl_P7.v.f_S52.f_S51.f_A50[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[0] path=P7/S53/S52/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 1); memcpy(&af_w, &af_wl_P8.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54 path=P8/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 4); memcpy(&af_w, &af_wl_P9.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55 path=P9/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L56, 1); memcpy(&af_w, &af_wl_P10.v.f_L56, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=P10/S67/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[0].f_L57, 8); memcpy(&af_w, &af_wl_P10.v.f_A61[0].f_L57, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[0] path=P10/S67/A61[0]/S60/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[0].f_L58, 8); memcpy(&af_w, &af_wl_P10.v.f_A61[0].f_L58, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[0] path=P10/S67/A61[0]/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[0].f_L59, 8); memcpy(&af_w, &af_wl_P10.v.f_A61[0].f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[0] path=P10/S67/A61[0]/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[1].f_L57, 8); memcpy(&af_w, &af_wl_P10.v.f_A61[1].f_L57, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[1] path=P10/S67/A61[1]/S60/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[1].f_L58, 8); memcpy(&af_w, &af_wl_P10.v.f_A61[1].f_L58, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[1] path=P10/S67/A61[1]/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A61[1].f_L59, 8); memcpy(&af_w, &af_wl_P10.v.f_A61[1].f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[1] path=P10/S67/A61[1]/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L62, 8); memcpy(&af_w, &af_wl_P10.v.f_L62, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62 path=P10/S67/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S65.f_A64[0], 8); memcpy(&af_w, &af_wl_P10.v.f_S65.f_A64[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0] path=P10/S67/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S65.f_A64[1], 8); memcpy(&af_w, &af_wl_P10.v.f_S65.f_A64[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1] path=P10/S67/S65/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S65.f_A64[2], 8); memcpy(&af_w, &af_wl_P10.v.f_S65.f_A64[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[2] path=P10/S67/S65/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L66, 8); memcpy(&af_w, &af_wl_P10.v.f_L66, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66 path=P10/S67/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L68, 4); memcpy(&af_w, &af_wl_P11.v.f_L68, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L68 path=P11/S69/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S2.f_L0, 1); memcpy(&af_w, &af_wp_P0.v.f_S2.f_L0, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S7/S2/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S2.f_L1, 4); memcpy(&af_w, &af_wp_P0.v.f_S2.f_L1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P0/S7/S2/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L3, 2); memcpy(&af_w, &af_wp_P0.v.f_L3, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P0/S7/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L4, 2); memcpy(&af_w, &af_wp_P0.v.f_L4, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P0/S7/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L5, 4); memcpy(&af_w, &af_wp_P0.v.f_L5, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P0/S7/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L6, 8); memcpy(&af_w, &af_wp_P0.v.f_L6, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=preserve-closure:P0/S7/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P1/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 4); memcpy(&af_w, &af_wp_P2.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=preserve-closure:P2/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[0].f_A11[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A11[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0][0] path=preserve-closure:P3/S19/A15[0]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[0].f_A11[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A11[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0][1] path=preserve-closure:P3/S19/A15[0]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[0].f_A11[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A11[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0][2] path=preserve-closure:P3/S19/A15[0]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[0].f_A13[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A13[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][0] path=preserve-closure:P3/S19/A15[0]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[0].f_A13[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[0].f_A13[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][1] path=preserve-closure:P3/S19/A15[0]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[1].f_A11[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A11[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1][0] path=preserve-closure:P3/S19/A15[1]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[1].f_A11[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A11[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1][1] path=preserve-closure:P3/S19/A15[1]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[1].f_A11[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A11[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1][2] path=preserve-closure:P3/S19/A15[1]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[1].f_A13[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A13[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1][0] path=preserve-closure:P3/S19/A15[1]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[1].f_A13[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[1].f_A13[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1][1] path=preserve-closure:P3/S19/A15[1]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[2].f_A11[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A11[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2][0] path=preserve-closure:P3/S19/A15[2]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[2].f_A11[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A11[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2][1] path=preserve-closure:P3/S19/A15[2]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[2].f_A11[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A11[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2][2] path=preserve-closure:P3/S19/A15[2]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[2].f_A13[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A13[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[2][0] path=preserve-closure:P3/S19/A15[2]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[2].f_A13[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[2].f_A13[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[2][1] path=preserve-closure:P3/S19/A15[2]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[3].f_A11[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A11[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[3][0] path=preserve-closure:P3/S19/A15[3]/S14/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[3].f_A11[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A11[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[3][1] path=preserve-closure:P3/S19/A15[3]/S14/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[3].f_A11[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A11[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[3][2] path=preserve-closure:P3/S19/A15[3]/S14/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[3].f_A13[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A13[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[3][0] path=preserve-closure:P3/S19/A15[3]/S14/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A15[3].f_A13[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A15[3].f_A13[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[3][1] path=preserve-closure:P3/S19/A15[3]/S14/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S18.f_L16, 4); memcpy(&af_w, &af_wp_P3.v.f_S18.f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P3/S19/S18/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S18.f_L17, 8); memcpy(&af_w, &af_wp_P3.v.f_S18.f_L17, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P3/S19/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 2); memcpy(&af_w, &af_wp_P4.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=preserve-closure:P4/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v, 1); memcpy(&af_w, &af_wp_P5.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P5/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S27.f_L22, 8); memcpy(&af_w, &af_wp_P6.v.f_S27.f_L22, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=preserve-closure:P6/S30/S27/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S27.f_L23, 2); memcpy(&af_w, &af_wp_P6.v.f_S27.f_L23, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=preserve-closure:P6/S30/S27/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S27.f_A25[0], 8); memcpy(&af_w, &af_wp_P6.v.f_S27.f_A25[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0] path=preserve-closure:P6/S30/S27/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S27.f_L26, 4); memcpy(&af_w, &af_wp_P6.v.f_S27.f_L26, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P6/S30/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A29[0], 4); memcpy(&af_w, &af_wp_P6.v.f_A29[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=preserve-closure:P6/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A29[1], 4); memcpy(&af_w, &af_wp_P6.v.f_A29[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=preserve-closure:P6/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A29[2], 4); memcpy(&af_w, &af_wp_P6.v.f_A29[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=preserve-closure:P6/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A29[3], 4); memcpy(&af_w, &af_wp_P6.v.f_A29[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[3] path=preserve-closure:P6/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A32[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A32[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[0] path=preserve-closure:P7/S53/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A32[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A32[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[1] path=preserve-closure:P7/S53/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A32[2], 4); memcpy(&af_w, &af_wp_P7.v.f_A32[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[2] path=preserve-closure:P7/S53/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S39.f_L33, 4); memcpy(&af_w, &af_wp_P7.v.f_S39.f_L33, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P7/S53/S39/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S39.f_L34, 1); memcpy(&af_w, &af_wp_P7.v.f_S39.f_L34, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=preserve-closure:P7/S53/S39/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S39.f_L35, 1); memcpy(&af_w, &af_wp_P7.v.f_S39.f_L35, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P7/S53/S39/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S39.f_L36, 8); memcpy(&af_w, &af_wp_P7.v.f_S39.f_L36, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36 path=preserve-closure:P7/S53/S39/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S39.f_A38[0], 4); memcpy(&af_w, &af_wp_P7.v.f_S39.f_A38[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=preserve-closure:P7/S53/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S39.f_A38[1], 4); memcpy(&af_w, &af_wp_P7.v.f_S39.f_A38[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[1] path=preserve-closure:P7/S53/S39/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_L40, 4); memcpy(&af_w, &af_wp_P7.v.f_L40, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40 path=preserve-closure:P7/S53/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_L41, 8); memcpy(&af_w, &af_wp_P7.v.f_S52.f_L41, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=preserve-closure:P7/S53/S52/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_L42, 8); memcpy(&af_w, &af_wp_P7.v.f_S52.f_L42, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=preserve-closure:P7/S53/S52/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A44[0], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A44[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=preserve-closure:P7/S53/S52/S51/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A44[1], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A44[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[1] path=preserve-closure:P7/S53/S52/S51/A44[1]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A44[2], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A44[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[2] path=preserve-closure:P7/S53/S52/S51/A44[2]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A44[3], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A44[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[3] path=preserve-closure:P7/S53/S52/S51/A44[3]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A46[0], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A46[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0] path=preserve-closure:P7/S53/S52/S51/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A46[1], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A46[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[1] path=preserve-closure:P7/S53/S52/S51/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A46[2], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A46[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[2] path=preserve-closure:P7/S53/S52/S51/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A46[3], 1); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A46[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[3] path=preserve-closure:P7/S53/S52/S51/A46[3]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_L47, 4); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_L47, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=preserve-closure:P7/S53/S52/S51/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_L48, 4); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=preserve-closure:P7/S53/S52/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S52.f_S51.f_A50[0], 4); memcpy(&af_w, &af_wp_P7.v.f_S52.f_S51.f_A50[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[0] path=preserve-closure:P7/S53/S52/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v, 1); memcpy(&af_w, &af_wp_P8.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54 path=preserve-closure:P8/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v, 4); memcpy(&af_w, &af_wp_P9.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55 path=preserve-closure:P9/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L56, 1); memcpy(&af_w, &af_wp_P10.v.f_L56, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=preserve-closure:P10/S67/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A61[0].f_L57, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[0].f_L57, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[0] path=preserve-closure:P10/S67/A61[0]/S60/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A61[0].f_L58, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[0].f_L58, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[0] path=preserve-closure:P10/S67/A61[0]/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A61[0].f_L59, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[0].f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[0] path=preserve-closure:P10/S67/A61[0]/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A61[1].f_L57, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[1].f_L57, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[1] path=preserve-closure:P10/S67/A61[1]/S60/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A61[1].f_L58, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[1].f_L58, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[1] path=preserve-closure:P10/S67/A61[1]/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A61[1].f_L59, 8); memcpy(&af_w, &af_wp_P10.v.f_A61[1].f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[1] path=preserve-closure:P10/S67/A61[1]/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L62, 8); memcpy(&af_w, &af_wp_P10.v.f_L62, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62 path=preserve-closure:P10/S67/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S65.f_A64[0], 8); memcpy(&af_w, &af_wp_P10.v.f_S65.f_A64[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0] path=preserve-closure:P10/S67/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S65.f_A64[1], 8); memcpy(&af_w, &af_wp_P10.v.f_S65.f_A64[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1] path=preserve-closure:P10/S67/S65/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S65.f_A64[2], 8); memcpy(&af_w, &af_wp_P10.v.f_S65.f_A64[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[2] path=preserve-closure:P10/S67/S65/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L66, 8); memcpy(&af_w, &af_wp_P10.v.f_L66, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66 path=preserve-closure:P10/S67/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_L68, 4); memcpy(&af_w, &af_wp_P11.v.f_L68, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L68 path=preserve-closure:P11/S69/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v, 1); memcpy(&af_w, &af_exp, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L70 path=RET/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 1); memcpy(&af_w, &af_rc_cl.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L70 path=cross:RET/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
