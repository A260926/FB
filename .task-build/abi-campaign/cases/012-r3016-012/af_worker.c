/* AUTO-GENERATED two-direction oracle worker for case r3016-012. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;
extern af_arg_P2_t af_obs_P2;
extern af_arg_P3_t af_obs_P3;
extern af_arg_P4_t af_obs_P4;
extern af_arg_P5_t af_obs_P5;
extern af_arg_P6_t af_obs_P6;
extern af_arg_P7_t af_obs_P7;
extern af_arg_P8_t af_obs_P8;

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

static ffi_type *af_ffi_S5_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S5 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S5_el };

static ffi_type *af_ffi_S8_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &af_ffi_S5,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S8 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S8_el };

static ffi_type *af_ffi_S12_el[] = {
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S12 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S12_el };

static ffi_type *af_ffi_S16_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S16 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S16_el };

static ffi_type *af_ffi_S21_el[] = {
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S21 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S21_el };

static ffi_type *af_ffi_S27_el[] = {
    &ffi_type_sint32,
    &af_ffi_S21,
    &af_ffi_S21,
    &af_ffi_S21,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S27 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S27_el };

static ffi_type *af_ffi_S38_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S38 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S38_el };

static ffi_type *af_ffi_S40_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &af_ffi_S38,
    NULL
};
static ffi_type af_ffi_S40 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S40_el };

static ffi_type *af_ffi_S46_el[] = {
    &ffi_type_double,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S46 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S46_el };

static ffi_type *af_ffi_S50_el[] = {
    &ffi_type_uint64,
    &ffi_type_sint8,
    &af_ffi_S46,
    &ffi_type_uint64,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S50 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S50_el };

static ffi_type *af_ffi_S53_el[] = {
    &ffi_type_uint64,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S53 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S53_el };

static ffi_type *af_ffi_S60_el[] = {
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S60 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S60_el };

static ffi_type *af_ffi_S61_el[] = {
    &af_ffi_S60,
    NULL
};
static ffi_type af_ffi_S61 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S61_el };

static ffi_type *af_ffi_S62_el[] = {
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_sint32,
    &ffi_type_float,
    &af_ffi_S61,
    NULL
};
static ffi_type af_ffi_S62 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S62_el };

static ffi_type *af_ffi_S73_el[] = {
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
static ffi_type af_ffi_S73 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S73_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S8, af_off);
        printf("FL S8 %zu %u\n", (size_t)af_ffi_S8.size, (unsigned)af_ffi_S8.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S8.elements[af_i] != NULL) {
                printf("FO S8 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S8 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S5, af_off);
        printf("FL S5 %zu %u\n", (size_t)af_ffi_S5.size, (unsigned)af_ffi_S5.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S5.elements[af_i] != NULL) {
                printf("FO S5 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S5 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S21, af_off);
        printf("FL S21 %zu %u\n", (size_t)af_ffi_S21.size, (unsigned)af_ffi_S21.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S21.elements[af_i] != NULL) {
                printf("FO S21 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S21 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S40, af_off);
        printf("FL S40 %zu %u\n", (size_t)af_ffi_S40.size, (unsigned)af_ffi_S40.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S40.elements[af_i] != NULL) {
                printf("FO S40 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S40 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S38, af_off);
        printf("FL S38 %zu %u\n", (size_t)af_ffi_S38.size, (unsigned)af_ffi_S38.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S38.elements[af_i] != NULL) {
                printf("FO S38 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S38 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S50, af_off);
        printf("FL S50 %zu %u\n", (size_t)af_ffi_S50.size, (unsigned)af_ffi_S50.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S50.elements[af_i] != NULL) {
                printf("FO S50 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S50 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S46, af_off);
        printf("FL S46 %zu %u\n", (size_t)af_ffi_S46.size, (unsigned)af_ffi_S46.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S46.elements[af_i] != NULL) {
                printf("FO S46 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S46 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S62, af_off);
        printf("FL S62 %zu %u\n", (size_t)af_ffi_S62.size, (unsigned)af_ffi_S62.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S62.elements[af_i] != NULL) {
                printf("FO S62 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S62 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S61, af_off);
        printf("FL S61 %zu %u\n", (size_t)af_ffi_S61.size, (unsigned)af_ffi_S61.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S61.elements[af_i] != NULL) {
                printf("FO S61 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S61 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S73, af_off);
        printf("FL S73 %zu %u\n", (size_t)af_ffi_S73.size, (unsigned)af_ffi_S73.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S73.elements[af_i] != NULL) {
                printf("FO S73 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S73 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
    af_R_t af_r;
    af_r.f_A64[0] = (uint64_t)((p_P8.f_L56) + (2));
    af_r.f_A64[1] = (uint64_t)((p_P3.f_A24[0]) + (p_P8.f_L58));
    af_r.f_A64[2] = (uint64_t)((p_P3.f_A22[1].f_L20) + (p_P4.f_A39[0].f_A35[0]));
    af_r.f_A66[0] = (double)(p_P3.f_A22[2].f_L19);
    af_r.f_A66[1] = (double)((p_P5.f_L47) + (3));
    af_r.f_L67 = (uint64_t)((p_P6.f_L51) + (2));
    af_r.f_L68 = (double)(p_P0.f_S5.f_A3[1]);
    af_r.f_A70[0] = (float)(p_P8.f_S61.f_S60.f_L59);
    af_r.f_A70[1] = (float)((p_P4.f_A39[0].f_A33[2]) + (3));
    af_r.f_A70[2] = (float)((p_P1.f_L10) + (p_P8.f_L58));
    af_r.f_A70[3] = (float)(p_P3.f_A22[1].f_L19);
    af_r.f_A72[0] = (int32_t)((p_P4.f_A39[0].f_A37[0]) + (p_P5.f_L47));
    af_r.f_A72[1] = (int32_t)(p_P5.f_L42);
    af_r.f_A72[2] = (int32_t)((p_P7) + (3));
    af_r.f_A72[3] = (int32_t)(p_P8.f_L55);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A1[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A1[1], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_S5.f_A3[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S5.f_A3[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000042010000ULL; memcpy(&(*dst).f_S5.f_L4, &af_b, 4); }
    { uint64_t af_b = 0x4004000000000000ULL; memcpy(&(*dst).f_A7[0], &af_b, 8); }
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst).f_A7[1], &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_A7[2], &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_L9, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L10, &af_b, 8); }
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst).f_L11, &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_L13, &af_b, 8); }
    { uint64_t af_b = 0xc008000000000000ULL; memcpy(&(*dst).f_L14, &af_b, 8); }
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst).f_L15, &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L17, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A22[0].f_L18, &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A22[0].f_L19, &af_b, 2); }
    { uint64_t af_b = 0x4050000000000000ULL; memcpy(&(*dst).f_A22[0].f_L20, &af_b, 8); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A22[1].f_L18, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A22[1].f_L19, &af_b, 2); }
    { uint64_t af_b = 0x4020000000000000ULL; memcpy(&(*dst).f_A22[1].f_L20, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A22[2].f_L18, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_A22[2].f_L19, &af_b, 2); }
    { uint64_t af_b = 0x4040200000000000ULL; memcpy(&(*dst).f_A22[2].f_L20, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_A24[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A24[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A24[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_L25, &af_b, 4); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_L26, &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_A29[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_A29[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_A29[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_A29[3], &af_b, 4); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A39[0].f_A31[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A39[0].f_A31[1], &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_A39[0].f_A31[2], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A39[0].f_A31[3], &af_b, 8); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_A39[0].f_A33[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A39[0].f_A33[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_A39[0].f_A33[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A39[0].f_A35[0], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A39[0].f_A35[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A39[0].f_A35[2], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A39[0].f_A35[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A39[0].f_A37[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A39[0].f_A37[1], &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_L41, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_L42, &af_b, 1); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_S46.f_L43, &af_b, 8); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S46.f_A45[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S46.f_A45[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_L47, &af_b, 8); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A49[0], &af_b, 1); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L51, &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_L52, &af_b, 8); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x4030000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_L55, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_L56, &af_b, 8); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_L57, &af_b, 4); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_L58, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_S61.f_S60.f_L59, &af_b, 8); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8);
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
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    memcpy(&l_P2, args[2], sizeof(l_P2));
    memcpy(&l_P3, args[3], sizeof(l_P3));
    memcpy(&l_P4, args[4], sizeof(l_P4));
    memcpy(&l_P5, args[5], sizeof(l_P5));
    memcpy(&l_P6, args[6], sizeof(l_P6));
    memcpy(&l_P7, args[7], sizeof(l_P7));
    memcpy(&l_P8, args[8], sizeof(l_P8));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4, l_P5, l_P6, l_P7, l_P8);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r3016-012\n");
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
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_S8;
    af_argtypes[1] = &af_ffi_S12;
    af_argtypes[2] = &af_ffi_S16;
    af_argtypes[3] = &af_ffi_S27;
    af_argtypes[4] = &af_ffi_S40;
    af_argtypes[5] = &af_ffi_S50;
    af_argtypes[6] = &af_ffi_S53;
    af_argtypes[7] = &ffi_type_double;
    af_argtypes[8] = &af_ffi_S62;
    af_argtypes[9] = NULL;
    ffi_type *af_rtype = &af_ffi_S73;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 9, af_rtype, af_argtypes);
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
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A64[0], 8); memcpy(&af_w, &af_exp.f_A64[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L63[0] path=RET/S73/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A64[1], 8); memcpy(&af_w, &af_exp.f_A64[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L63[1] path=RET/S73/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A64[2], 8); memcpy(&af_w, &af_exp.f_A64[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L63[2] path=RET/S73/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A66[0], 8); memcpy(&af_w, &af_exp.f_A66[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L65[0] path=RET/S73/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A66[1], 8); memcpy(&af_w, &af_exp.f_A66[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L65[1] path=RET/S73/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L67, 8); memcpy(&af_w, &af_exp.f_L67, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L67 path=RET/S73/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L68, 8); memcpy(&af_w, &af_exp.f_L68, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L68 path=RET/S73/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A70[0], 4); memcpy(&af_w, &af_exp.f_A70[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L69[0] path=RET/S73/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A70[1], 4); memcpy(&af_w, &af_exp.f_A70[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L69[1] path=RET/S73/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A70[2], 4); memcpy(&af_w, &af_exp.f_A70[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L69[2] path=RET/S73/A70[2]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A70[3], 4); memcpy(&af_w, &af_exp.f_A70[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L69[3] path=RET/S73/A70[3]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A72[0], 4); memcpy(&af_w, &af_exp.f_A72[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L71[0] path=RET/S73/A72[0]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A72[1], 4); memcpy(&af_w, &af_exp.f_A72[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L71[1] path=RET/S73/A72[1]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A72[2], 4); memcpy(&af_w, &af_exp.f_A72[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L71[2] path=RET/S73/A72[2]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A72[3], 4); memcpy(&af_w, &af_exp.f_A72[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L71[3] path=RET/S73/A72[3]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    af_check_guard(af_wc_P5.g0, af_guard_magic("arg:P5:call:g0"), "call", "arg:P5:call:g0", &n_call);
    af_check_guard(af_wc_P5.g1, af_guard_magic("arg:P5:call:g1"), "call", "arg:P5:call:g1", &n_call);
    af_check_guard(af_wc_P6.g0, af_guard_magic("arg:P6:call:g0"), "call", "arg:P6:call:g0", &n_call);
    af_check_guard(af_wc_P6.g1, af_guard_magic("arg:P6:call:g1"), "call", "arg:P6:call:g1", &n_call);
    af_check_guard(af_wc_P7.g0, af_guard_magic("arg:P7:call:g0"), "call", "arg:P7:call:g0", &n_call);
    af_check_guard(af_wc_P7.g1, af_guard_magic("arg:P7:call:g1"), "call", "arg:P7:call:g1", &n_call);
    af_check_guard(af_wc_P8.g0, af_guard_magic("arg:P8:call:g0"), "call", "arg:P8:call:g0", &n_call);
    af_check_guard(af_wc_P8.g1, af_guard_magic("arg:P8:call:g1"), "call", "arg:P8:call:g1", &n_call);
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A1[0], 4); memcpy(&af_w, &af_wc_P0.v.f_A1[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0[0] path=P0/S8/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A1[1], 4); memcpy(&af_w, &af_wc_P0.v.f_A1[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0[1] path=P0/S8/A1[1]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S5.f_A3[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S5.f_A3[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0] path=P0/S8/S5/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S5.f_A3[1], 4); memcpy(&af_w, &af_wc_P0.v.f_S5.f_A3[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1] path=P0/S8/S5/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S5.f_L4, 4); memcpy(&af_w, &af_wc_P0.v.f_S5.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P0/S8/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A7[0], 8); memcpy(&af_w, &af_wc_P0.v.f_A7[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=P0/S8/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A7[1], 8); memcpy(&af_w, &af_wc_P0.v.f_A7[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=P0/S8/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A7[2], 8); memcpy(&af_w, &af_wc_P0.v.f_A7[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[2] path=P0/S8/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L9, 1); memcpy(&af_w, &af_wc_P1.v.f_L9, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=P1/S12/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L10, 8); memcpy(&af_w, &af_wc_P1.v.f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=P1/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L11, 8); memcpy(&af_w, &af_wc_P1.v.f_L11, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P1/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L13, 8); memcpy(&af_w, &af_wc_P2.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P2/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L14, 8); memcpy(&af_w, &af_wc_P2.v.f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P2/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L15, 8); memcpy(&af_w, &af_wc_P2.v.f_L15, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=P2/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L17, 4); memcpy(&af_w, &af_wc_P3.v.f_L17, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P3/S27/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[0].f_L18, 1); memcpy(&af_w, &af_wc_P3.v.f_A22[0].f_L18, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=P3/S27/A22[0]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[0].f_L19, 2); memcpy(&af_w, &af_wc_P3.v.f_A22[0].f_L19, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=P3/S27/A22[0]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[0].f_L20, 8); memcpy(&af_w, &af_wc_P3.v.f_A22[0].f_L20, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0] path=P3/S27/A22[0]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[1].f_L18, 1); memcpy(&af_w, &af_wc_P3.v.f_A22[1].f_L18, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[1] path=P3/S27/A22[1]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[1].f_L19, 2); memcpy(&af_w, &af_wc_P3.v.f_A22[1].f_L19, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=P3/S27/A22[1]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[1].f_L20, 8); memcpy(&af_w, &af_wc_P3.v.f_A22[1].f_L20, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[1] path=P3/S27/A22[1]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[2].f_L18, 1); memcpy(&af_w, &af_wc_P3.v.f_A22[2].f_L18, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[2] path=P3/S27/A22[2]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[2].f_L19, 2); memcpy(&af_w, &af_wc_P3.v.f_A22[2].f_L19, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2] path=P3/S27/A22[2]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[2].f_L20, 8); memcpy(&af_w, &af_wc_P3.v.f_A22[2].f_L20, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[2] path=P3/S27/A22[2]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A24[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A24[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0] path=P3/S27/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A24[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A24[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1] path=P3/S27/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A24[2], 4); memcpy(&af_w, &af_wc_P3.v.f_A24[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[2] path=P3/S27/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L25, 4); memcpy(&af_w, &af_wc_P3.v.f_L25, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P3/S27/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L26, 8); memcpy(&af_w, &af_wc_P3.v.f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P3/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A29[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A29[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=P4/S40/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A29[1], 4); memcpy(&af_w, &af_wc_P4.v.f_A29[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=P4/S40/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A29[2], 4); memcpy(&af_w, &af_wc_P4.v.f_A29[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=P4/S40/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A29[3], 4); memcpy(&af_w, &af_wc_P4.v.f_A29[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[3] path=P4/S40/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A31[0], 8); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A31[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0][0] path=P4/S40/A39[0]/S38/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A31[1], 8); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A31[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0][1] path=P4/S40/A39[0]/S38/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A31[2], 8); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A31[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0][2] path=P4/S40/A39[0]/S38/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A31[3], 8); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A31[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0][3] path=P4/S40/A39[0]/S38/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A33[0], 2); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A33[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0][0] path=P4/S40/A39[0]/S38/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A33[1], 2); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A33[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0][1] path=P4/S40/A39[0]/S38/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A33[2], 2); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A33[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0][2] path=P4/S40/A39[0]/S38/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A35[0], 1); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A35[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][0] path=P4/S40/A39[0]/S38/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A35[1], 1); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A35[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][1] path=P4/S40/A39[0]/S38/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A35[2], 1); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A35[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][2] path=P4/S40/A39[0]/S38/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A35[3], 1); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A35[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][3] path=P4/S40/A39[0]/S38/A35[3]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A37[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A37[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][0] path=P4/S40/A39[0]/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A37[1], 4); memcpy(&af_w, &af_wc_P4.v.f_A39[0].f_A37[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][1] path=P4/S40/A39[0]/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L41, 8); memcpy(&af_w, &af_wc_P5.v.f_L41, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=P5/S50/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L42, 1); memcpy(&af_w, &af_wc_P5.v.f_L42, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=P5/S50/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S46.f_L43, 8); memcpy(&af_w, &af_wc_P5.v.f_S46.f_L43, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=P5/S50/S46/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S46.f_A45[0], 4); memcpy(&af_w, &af_wc_P5.v.f_S46.f_A45[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[0] path=P5/S50/S46/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S46.f_A45[1], 4); memcpy(&af_w, &af_wc_P5.v.f_S46.f_A45[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[1] path=P5/S50/S46/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L47, 8); memcpy(&af_w, &af_wc_P5.v.f_L47, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=P5/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A49[0], 1); memcpy(&af_w, &af_wc_P5.v.f_A49[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0] path=P5/S50/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L51, 8); memcpy(&af_w, &af_wc_P6.v.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=P6/S53/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L52, 8); memcpy(&af_w, &af_wc_P6.v.f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=P6/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 8); memcpy(&af_w, &af_wc_P7.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54 path=P7/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L55, 1); memcpy(&af_w, &af_wc_P8.v.f_L55, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55 path=P8/S62/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L56, 8); memcpy(&af_w, &af_wc_P8.v.f_L56, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=P8/S62/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L57, 4); memcpy(&af_w, &af_wc_P8.v.f_L57, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57 path=P8/S62/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L58, 4); memcpy(&af_w, &af_wc_P8.v.f_L58, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=P8/S62/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_S61.f_S60.f_L59, 8); memcpy(&af_w, &af_wc_P8.v.f_S61.f_S60.f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=P8/S62/S61/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A1[0], 4); memcpy(&af_w, &af_wp_P0.v.f_A1[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0[0] path=preserve:P0/S8/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A1[1], 4); memcpy(&af_w, &af_wp_P0.v.f_A1[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0[1] path=preserve:P0/S8/A1[1]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S5.f_A3[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S5.f_A3[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0] path=preserve:P0/S8/S5/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S5.f_A3[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S5.f_A3[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1] path=preserve:P0/S8/S5/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S5.f_L4, 4); memcpy(&af_w, &af_wp_P0.v.f_S5.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P0/S8/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A7[0], 8); memcpy(&af_w, &af_wp_P0.v.f_A7[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=preserve:P0/S8/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A7[1], 8); memcpy(&af_w, &af_wp_P0.v.f_A7[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=preserve:P0/S8/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A7[2], 8); memcpy(&af_w, &af_wp_P0.v.f_A7[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[2] path=preserve:P0/S8/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L9, 1); memcpy(&af_w, &af_wp_P1.v.f_L9, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=preserve:P1/S12/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L10, 8); memcpy(&af_w, &af_wp_P1.v.f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=preserve:P1/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L11, 8); memcpy(&af_w, &af_wp_P1.v.f_L11, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P1/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L13, 8); memcpy(&af_w, &af_wp_P2.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P2/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L14, 8); memcpy(&af_w, &af_wp_P2.v.f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P2/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L15, 8); memcpy(&af_w, &af_wp_P2.v.f_L15, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=preserve:P2/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L17, 4); memcpy(&af_w, &af_wp_P3.v.f_L17, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P3/S27/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[0].f_L18, 1); memcpy(&af_w, &af_wp_P3.v.f_A22[0].f_L18, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=preserve:P3/S27/A22[0]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[0].f_L19, 2); memcpy(&af_w, &af_wp_P3.v.f_A22[0].f_L19, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=preserve:P3/S27/A22[0]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[0].f_L20, 8); memcpy(&af_w, &af_wp_P3.v.f_A22[0].f_L20, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0] path=preserve:P3/S27/A22[0]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[1].f_L18, 1); memcpy(&af_w, &af_wp_P3.v.f_A22[1].f_L18, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[1] path=preserve:P3/S27/A22[1]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[1].f_L19, 2); memcpy(&af_w, &af_wp_P3.v.f_A22[1].f_L19, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=preserve:P3/S27/A22[1]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[1].f_L20, 8); memcpy(&af_w, &af_wp_P3.v.f_A22[1].f_L20, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[1] path=preserve:P3/S27/A22[1]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[2].f_L18, 1); memcpy(&af_w, &af_wp_P3.v.f_A22[2].f_L18, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[2] path=preserve:P3/S27/A22[2]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[2].f_L19, 2); memcpy(&af_w, &af_wp_P3.v.f_A22[2].f_L19, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2] path=preserve:P3/S27/A22[2]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[2].f_L20, 8); memcpy(&af_w, &af_wp_P3.v.f_A22[2].f_L20, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[2] path=preserve:P3/S27/A22[2]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A24[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A24[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0] path=preserve:P3/S27/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A24[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A24[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1] path=preserve:P3/S27/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A24[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A24[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[2] path=preserve:P3/S27/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L25, 4); memcpy(&af_w, &af_wp_P3.v.f_L25, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P3/S27/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L26, 8); memcpy(&af_w, &af_wp_P3.v.f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P3/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A29[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A29[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=preserve:P4/S40/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A29[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A29[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=preserve:P4/S40/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A29[2], 4); memcpy(&af_w, &af_wp_P4.v.f_A29[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=preserve:P4/S40/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A29[3], 4); memcpy(&af_w, &af_wp_P4.v.f_A29[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[3] path=preserve:P4/S40/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A31[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A31[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0][0] path=preserve:P4/S40/A39[0]/S38/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A31[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A31[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0][1] path=preserve:P4/S40/A39[0]/S38/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A31[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A31[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0][2] path=preserve:P4/S40/A39[0]/S38/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A31[3], 8); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A31[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0][3] path=preserve:P4/S40/A39[0]/S38/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A33[0], 2); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A33[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0][0] path=preserve:P4/S40/A39[0]/S38/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A33[1], 2); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A33[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0][1] path=preserve:P4/S40/A39[0]/S38/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A33[2], 2); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A33[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0][2] path=preserve:P4/S40/A39[0]/S38/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A35[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A35[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][0] path=preserve:P4/S40/A39[0]/S38/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A35[1], 1); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A35[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][1] path=preserve:P4/S40/A39[0]/S38/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A35[2], 1); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A35[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][2] path=preserve:P4/S40/A39[0]/S38/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A35[3], 1); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A35[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][3] path=preserve:P4/S40/A39[0]/S38/A35[3]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A37[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A37[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][0] path=preserve:P4/S40/A39[0]/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A39[0].f_A37[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A37[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][1] path=preserve:P4/S40/A39[0]/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L41, 8); memcpy(&af_w, &af_wp_P5.v.f_L41, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=preserve:P5/S50/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L42, 1); memcpy(&af_w, &af_wp_P5.v.f_L42, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=preserve:P5/S50/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S46.f_L43, 8); memcpy(&af_w, &af_wp_P5.v.f_S46.f_L43, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=preserve:P5/S50/S46/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S46.f_A45[0], 4); memcpy(&af_w, &af_wp_P5.v.f_S46.f_A45[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[0] path=preserve:P5/S50/S46/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S46.f_A45[1], 4); memcpy(&af_w, &af_wp_P5.v.f_S46.f_A45[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[1] path=preserve:P5/S50/S46/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L47, 8); memcpy(&af_w, &af_wp_P5.v.f_L47, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=preserve:P5/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A49[0], 1); memcpy(&af_w, &af_wp_P5.v.f_A49[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0] path=preserve:P5/S50/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L51, 8); memcpy(&af_w, &af_wp_P6.v.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=preserve:P6/S53/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L52, 8); memcpy(&af_w, &af_wp_P6.v.f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=preserve:P6/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 8); memcpy(&af_w, &af_wp_P7.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54 path=preserve:P7/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L55, 1); memcpy(&af_w, &af_wp_P8.v.f_L55, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55 path=preserve:P8/S62/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L56, 8); memcpy(&af_w, &af_wp_P8.v.f_L56, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=preserve:P8/S62/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L57, 4); memcpy(&af_w, &af_wp_P8.v.f_L57, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57 path=preserve:P8/S62/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L58, 4); memcpy(&af_w, &af_wp_P8.v.f_L58, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=preserve:P8/S62/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_S61.f_S60.f_L59, 8); memcpy(&af_w, &af_wp_P8.v.f_S61.f_S60.f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=preserve:P8/S62/S61/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A64[0], 8); memcpy(&af_w, &af_exp.f_A64[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L63[0] path=RET/S73/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A64[1], 8); memcpy(&af_w, &af_exp.f_A64[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L63[1] path=RET/S73/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A64[2], 8); memcpy(&af_w, &af_exp.f_A64[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L63[2] path=RET/S73/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A66[0], 8); memcpy(&af_w, &af_exp.f_A66[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L65[0] path=RET/S73/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A66[1], 8); memcpy(&af_w, &af_exp.f_A66[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L65[1] path=RET/S73/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L67, 8); memcpy(&af_w, &af_exp.f_L67, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L67 path=RET/S73/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L68, 8); memcpy(&af_w, &af_exp.f_L68, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L68 path=RET/S73/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[0], 4); memcpy(&af_w, &af_exp.f_A70[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L69[0] path=RET/S73/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[1], 4); memcpy(&af_w, &af_exp.f_A70[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L69[1] path=RET/S73/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[2], 4); memcpy(&af_w, &af_exp.f_A70[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L69[2] path=RET/S73/A70[2]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[3], 4); memcpy(&af_w, &af_exp.f_A70[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L69[3] path=RET/S73/A70[3]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A72[0], 4); memcpy(&af_w, &af_exp.f_A72[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L71[0] path=RET/S73/A72[0]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A72[1], 4); memcpy(&af_w, &af_exp.f_A72[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L71[1] path=RET/S73/A72[1]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A72[2], 4); memcpy(&af_w, &af_exp.f_A72[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L71[2] path=RET/S73/A72[2]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A72[3], 4); memcpy(&af_w, &af_exp.f_A72[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L71[3] path=RET/S73/A72[3]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v, af_wl_P5.v, af_wl_P6.v, af_wl_P7.v, af_wl_P8.v);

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
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A1[0], 4); memcpy(&af_w, &af_wl_P0.v.f_A1[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0[0] path=P0/S8/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A1[1], 4); memcpy(&af_w, &af_wl_P0.v.f_A1[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0[1] path=P0/S8/A1[1]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S5.f_A3[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S5.f_A3[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0] path=P0/S8/S5/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S5.f_A3[1], 4); memcpy(&af_w, &af_wl_P0.v.f_S5.f_A3[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1] path=P0/S8/S5/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S5.f_L4, 4); memcpy(&af_w, &af_wl_P0.v.f_S5.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P0/S8/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A7[0], 8); memcpy(&af_w, &af_wl_P0.v.f_A7[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=P0/S8/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A7[1], 8); memcpy(&af_w, &af_wl_P0.v.f_A7[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=P0/S8/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A7[2], 8); memcpy(&af_w, &af_wl_P0.v.f_A7[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[2] path=P0/S8/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L9, 1); memcpy(&af_w, &af_wl_P1.v.f_L9, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=P1/S12/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L10, 8); memcpy(&af_w, &af_wl_P1.v.f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=P1/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L11, 8); memcpy(&af_w, &af_wl_P1.v.f_L11, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P1/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L13, 8); memcpy(&af_w, &af_wl_P2.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P2/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L14, 8); memcpy(&af_w, &af_wl_P2.v.f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P2/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L15, 8); memcpy(&af_w, &af_wl_P2.v.f_L15, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=P2/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L17, 4); memcpy(&af_w, &af_wl_P3.v.f_L17, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P3/S27/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[0].f_L18, 1); memcpy(&af_w, &af_wl_P3.v.f_A22[0].f_L18, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=P3/S27/A22[0]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[0].f_L19, 2); memcpy(&af_w, &af_wl_P3.v.f_A22[0].f_L19, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=P3/S27/A22[0]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[0].f_L20, 8); memcpy(&af_w, &af_wl_P3.v.f_A22[0].f_L20, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0] path=P3/S27/A22[0]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[1].f_L18, 1); memcpy(&af_w, &af_wl_P3.v.f_A22[1].f_L18, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[1] path=P3/S27/A22[1]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[1].f_L19, 2); memcpy(&af_w, &af_wl_P3.v.f_A22[1].f_L19, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=P3/S27/A22[1]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[1].f_L20, 8); memcpy(&af_w, &af_wl_P3.v.f_A22[1].f_L20, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[1] path=P3/S27/A22[1]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[2].f_L18, 1); memcpy(&af_w, &af_wl_P3.v.f_A22[2].f_L18, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[2] path=P3/S27/A22[2]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[2].f_L19, 2); memcpy(&af_w, &af_wl_P3.v.f_A22[2].f_L19, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2] path=P3/S27/A22[2]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[2].f_L20, 8); memcpy(&af_w, &af_wl_P3.v.f_A22[2].f_L20, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[2] path=P3/S27/A22[2]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A24[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A24[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0] path=P3/S27/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A24[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A24[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1] path=P3/S27/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A24[2], 4); memcpy(&af_w, &af_wl_P3.v.f_A24[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[2] path=P3/S27/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L25, 4); memcpy(&af_w, &af_wl_P3.v.f_L25, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P3/S27/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L26, 8); memcpy(&af_w, &af_wl_P3.v.f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P3/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A29[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A29[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=P4/S40/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A29[1], 4); memcpy(&af_w, &af_wl_P4.v.f_A29[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=P4/S40/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A29[2], 4); memcpy(&af_w, &af_wl_P4.v.f_A29[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=P4/S40/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A29[3], 4); memcpy(&af_w, &af_wl_P4.v.f_A29[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[3] path=P4/S40/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A31[0], 8); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A31[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0][0] path=P4/S40/A39[0]/S38/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A31[1], 8); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A31[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0][1] path=P4/S40/A39[0]/S38/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A31[2], 8); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A31[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0][2] path=P4/S40/A39[0]/S38/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A31[3], 8); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A31[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0][3] path=P4/S40/A39[0]/S38/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A33[0], 2); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A33[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0][0] path=P4/S40/A39[0]/S38/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A33[1], 2); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A33[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0][1] path=P4/S40/A39[0]/S38/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A33[2], 2); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A33[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0][2] path=P4/S40/A39[0]/S38/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A35[0], 1); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A35[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][0] path=P4/S40/A39[0]/S38/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A35[1], 1); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A35[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][1] path=P4/S40/A39[0]/S38/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A35[2], 1); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A35[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][2] path=P4/S40/A39[0]/S38/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A35[3], 1); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A35[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][3] path=P4/S40/A39[0]/S38/A35[3]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A37[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A37[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][0] path=P4/S40/A39[0]/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A39[0].f_A37[1], 4); memcpy(&af_w, &af_wl_P4.v.f_A39[0].f_A37[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][1] path=P4/S40/A39[0]/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L41, 8); memcpy(&af_w, &af_wl_P5.v.f_L41, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=P5/S50/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L42, 1); memcpy(&af_w, &af_wl_P5.v.f_L42, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=P5/S50/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S46.f_L43, 8); memcpy(&af_w, &af_wl_P5.v.f_S46.f_L43, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=P5/S50/S46/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S46.f_A45[0], 4); memcpy(&af_w, &af_wl_P5.v.f_S46.f_A45[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[0] path=P5/S50/S46/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S46.f_A45[1], 4); memcpy(&af_w, &af_wl_P5.v.f_S46.f_A45[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[1] path=P5/S50/S46/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L47, 8); memcpy(&af_w, &af_wl_P5.v.f_L47, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=P5/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A49[0], 1); memcpy(&af_w, &af_wl_P5.v.f_A49[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0] path=P5/S50/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L51, 8); memcpy(&af_w, &af_wl_P6.v.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=P6/S53/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L52, 8); memcpy(&af_w, &af_wl_P6.v.f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=P6/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 8); memcpy(&af_w, &af_wl_P7.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54 path=P7/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L55, 1); memcpy(&af_w, &af_wl_P8.v.f_L55, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55 path=P8/S62/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L56, 8); memcpy(&af_w, &af_wl_P8.v.f_L56, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=P8/S62/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L57, 4); memcpy(&af_w, &af_wl_P8.v.f_L57, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57 path=P8/S62/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L58, 4); memcpy(&af_w, &af_wl_P8.v.f_L58, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=P8/S62/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_S61.f_S60.f_L59, 8); memcpy(&af_w, &af_wl_P8.v.f_S61.f_S60.f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=P8/S62/S61/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A1[0], 4); memcpy(&af_w, &af_wp_P0.v.f_A1[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0[0] path=preserve-closure:P0/S8/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A1[1], 4); memcpy(&af_w, &af_wp_P0.v.f_A1[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0[1] path=preserve-closure:P0/S8/A1[1]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S5.f_A3[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S5.f_A3[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0] path=preserve-closure:P0/S8/S5/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S5.f_A3[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S5.f_A3[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1] path=preserve-closure:P0/S8/S5/A3[1]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S5.f_L4, 4); memcpy(&af_w, &af_wp_P0.v.f_S5.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P0/S8/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A7[0], 8); memcpy(&af_w, &af_wp_P0.v.f_A7[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=preserve-closure:P0/S8/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A7[1], 8); memcpy(&af_w, &af_wp_P0.v.f_A7[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=preserve-closure:P0/S8/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A7[2], 8); memcpy(&af_w, &af_wp_P0.v.f_A7[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[2] path=preserve-closure:P0/S8/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L9, 1); memcpy(&af_w, &af_wp_P1.v.f_L9, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=preserve-closure:P1/S12/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L10, 8); memcpy(&af_w, &af_wp_P1.v.f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=preserve-closure:P1/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L11, 8); memcpy(&af_w, &af_wp_P1.v.f_L11, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P1/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L13, 8); memcpy(&af_w, &af_wp_P2.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P2/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L14, 8); memcpy(&af_w, &af_wp_P2.v.f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P2/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L15, 8); memcpy(&af_w, &af_wp_P2.v.f_L15, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=preserve-closure:P2/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L17, 4); memcpy(&af_w, &af_wp_P3.v.f_L17, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P3/S27/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[0].f_L18, 1); memcpy(&af_w, &af_wp_P3.v.f_A22[0].f_L18, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=preserve-closure:P3/S27/A22[0]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[0].f_L19, 2); memcpy(&af_w, &af_wp_P3.v.f_A22[0].f_L19, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=preserve-closure:P3/S27/A22[0]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[0].f_L20, 8); memcpy(&af_w, &af_wp_P3.v.f_A22[0].f_L20, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0] path=preserve-closure:P3/S27/A22[0]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[1].f_L18, 1); memcpy(&af_w, &af_wp_P3.v.f_A22[1].f_L18, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[1] path=preserve-closure:P3/S27/A22[1]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[1].f_L19, 2); memcpy(&af_w, &af_wp_P3.v.f_A22[1].f_L19, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=preserve-closure:P3/S27/A22[1]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[1].f_L20, 8); memcpy(&af_w, &af_wp_P3.v.f_A22[1].f_L20, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[1] path=preserve-closure:P3/S27/A22[1]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[2].f_L18, 1); memcpy(&af_w, &af_wp_P3.v.f_A22[2].f_L18, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[2] path=preserve-closure:P3/S27/A22[2]/S21/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[2].f_L19, 2); memcpy(&af_w, &af_wp_P3.v.f_A22[2].f_L19, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2] path=preserve-closure:P3/S27/A22[2]/S21/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[2].f_L20, 8); memcpy(&af_w, &af_wp_P3.v.f_A22[2].f_L20, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[2] path=preserve-closure:P3/S27/A22[2]/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A24[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A24[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0] path=preserve-closure:P3/S27/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A24[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A24[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1] path=preserve-closure:P3/S27/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A24[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A24[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[2] path=preserve-closure:P3/S27/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L25, 4); memcpy(&af_w, &af_wp_P3.v.f_L25, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P3/S27/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L26, 8); memcpy(&af_w, &af_wp_P3.v.f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P3/S27/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A29[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A29[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=preserve-closure:P4/S40/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A29[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A29[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=preserve-closure:P4/S40/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A29[2], 4); memcpy(&af_w, &af_wp_P4.v.f_A29[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=preserve-closure:P4/S40/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A29[3], 4); memcpy(&af_w, &af_wp_P4.v.f_A29[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[3] path=preserve-closure:P4/S40/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A31[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A31[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0][0] path=preserve-closure:P4/S40/A39[0]/S38/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A31[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A31[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0][1] path=preserve-closure:P4/S40/A39[0]/S38/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A31[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A31[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0][2] path=preserve-closure:P4/S40/A39[0]/S38/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A31[3], 8); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A31[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0][3] path=preserve-closure:P4/S40/A39[0]/S38/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A33[0], 2); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A33[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0][0] path=preserve-closure:P4/S40/A39[0]/S38/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A33[1], 2); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A33[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0][1] path=preserve-closure:P4/S40/A39[0]/S38/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A33[2], 2); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A33[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0][2] path=preserve-closure:P4/S40/A39[0]/S38/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A35[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A35[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][0] path=preserve-closure:P4/S40/A39[0]/S38/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A35[1], 1); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A35[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][1] path=preserve-closure:P4/S40/A39[0]/S38/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A35[2], 1); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A35[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][2] path=preserve-closure:P4/S40/A39[0]/S38/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A35[3], 1); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A35[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][3] path=preserve-closure:P4/S40/A39[0]/S38/A35[3]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A37[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A37[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][0] path=preserve-closure:P4/S40/A39[0]/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A39[0].f_A37[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A39[0].f_A37[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][1] path=preserve-closure:P4/S40/A39[0]/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L41, 8); memcpy(&af_w, &af_wp_P5.v.f_L41, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=preserve-closure:P5/S50/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L42, 1); memcpy(&af_w, &af_wp_P5.v.f_L42, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=preserve-closure:P5/S50/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S46.f_L43, 8); memcpy(&af_w, &af_wp_P5.v.f_S46.f_L43, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=preserve-closure:P5/S50/S46/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S46.f_A45[0], 4); memcpy(&af_w, &af_wp_P5.v.f_S46.f_A45[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[0] path=preserve-closure:P5/S50/S46/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S46.f_A45[1], 4); memcpy(&af_w, &af_wp_P5.v.f_S46.f_A45[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[1] path=preserve-closure:P5/S50/S46/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L47, 8); memcpy(&af_w, &af_wp_P5.v.f_L47, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=preserve-closure:P5/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A49[0], 1); memcpy(&af_w, &af_wp_P5.v.f_A49[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0] path=preserve-closure:P5/S50/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L51, 8); memcpy(&af_w, &af_wp_P6.v.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=preserve-closure:P6/S53/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L52, 8); memcpy(&af_w, &af_wp_P6.v.f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=preserve-closure:P6/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 8); memcpy(&af_w, &af_wp_P7.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54 path=preserve-closure:P7/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L55, 1); memcpy(&af_w, &af_wp_P8.v.f_L55, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55 path=preserve-closure:P8/S62/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L56, 8); memcpy(&af_w, &af_wp_P8.v.f_L56, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=preserve-closure:P8/S62/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L57, 4); memcpy(&af_w, &af_wp_P8.v.f_L57, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57 path=preserve-closure:P8/S62/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L58, 4); memcpy(&af_w, &af_wp_P8.v.f_L58, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=preserve-closure:P8/S62/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_S61.f_S60.f_L59, 8); memcpy(&af_w, &af_wp_P8.v.f_S61.f_S60.f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=preserve-closure:P8/S62/S61/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A64[0], 8); memcpy(&af_w, &af_exp.f_A64[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L63[0] path=RET/S73/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A64[1], 8); memcpy(&af_w, &af_exp.f_A64[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L63[1] path=RET/S73/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A64[2], 8); memcpy(&af_w, &af_exp.f_A64[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L63[2] path=RET/S73/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A66[0], 8); memcpy(&af_w, &af_exp.f_A66[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L65[0] path=RET/S73/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A66[1], 8); memcpy(&af_w, &af_exp.f_A66[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L65[1] path=RET/S73/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L67, 8); memcpy(&af_w, &af_exp.f_L67, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L67 path=RET/S73/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L68, 8); memcpy(&af_w, &af_exp.f_L68, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L68 path=RET/S73/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A70[0], 4); memcpy(&af_w, &af_exp.f_A70[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L69[0] path=RET/S73/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A70[1], 4); memcpy(&af_w, &af_exp.f_A70[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L69[1] path=RET/S73/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A70[2], 4); memcpy(&af_w, &af_exp.f_A70[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L69[2] path=RET/S73/A70[2]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A70[3], 4); memcpy(&af_w, &af_exp.f_A70[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L69[3] path=RET/S73/A70[3]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A72[0], 4); memcpy(&af_w, &af_exp.f_A72[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L71[0] path=RET/S73/A72[0]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A72[1], 4); memcpy(&af_w, &af_exp.f_A72[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L71[1] path=RET/S73/A72[1]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A72[2], 4); memcpy(&af_w, &af_exp.f_A72[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L71[2] path=RET/S73/A72[2]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A72[3], 4); memcpy(&af_w, &af_exp.f_A72[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L71[3] path=RET/S73/A72[3]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A64[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A64[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L63[0] path=cross:RET/S73/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A64[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A64[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L63[1] path=cross:RET/S73/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A64[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A64[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L63[2] path=cross:RET/S73/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A66[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A66[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L65[0] path=cross:RET/S73/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A66[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A66[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L65[1] path=cross:RET/S73/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L67, 8); memcpy(&af_w, &af_rc_cl.v.f_L67, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L67 path=cross:RET/S73/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L68, 8); memcpy(&af_w, &af_rc_cl.v.f_L68, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L68 path=cross:RET/S73/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A70[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L69[0] path=cross:RET/S73/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A70[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L69[1] path=cross:RET/S73/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A70[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L69[2] path=cross:RET/S73/A70[2]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A70[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L69[3] path=cross:RET/S73/A70[3]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A72[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A72[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L71[0] path=cross:RET/S73/A72[0]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A72[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A72[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L71[1] path=cross:RET/S73/A72[1]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A72[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A72[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L71[2] path=cross:RET/S73/A72[2]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A72[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A72[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L71[3] path=cross:RET/S73/A72[3]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
