/* AUTO-GENERATED two-direction oracle worker for case r777-022. */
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
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S5 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S5_el };

static ffi_type *af_ffi_S11_el[] = {
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S11 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S11_el };

static ffi_type *af_ffi_S12_el[] = {
    &af_ffi_S5,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_float,
    &af_ffi_S11,
    NULL
};
static ffi_type af_ffi_S12 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S12_el };

static ffi_type *af_ffi_S16_el[] = {
    &ffi_type_uint64,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S16 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S16_el };

static ffi_type *af_ffi_S18_el[] = {
    &af_ffi_S12,
    &ffi_type_double,
    &af_ffi_S16,
    &af_ffi_S16,
    &af_ffi_S16,
    &af_ffi_S16,
    NULL
};
static ffi_type af_ffi_S18 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S18_el };

static ffi_type *af_ffi_S21_el[] = {
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S21 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S21_el };

static ffi_type *af_ffi_S25_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S25 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S25_el };

static ffi_type *af_ffi_S31_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S31 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S31_el };

static ffi_type *af_ffi_S41_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_sint8,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S41 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S41_el };

static ffi_type *af_ffi_S48_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S48 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S48_el };

static ffi_type *af_ffi_S49_el[] = {
    &ffi_type_float,
    &af_ffi_S41,
    &ffi_type_uint16,
    &af_ffi_S48,
    NULL
};
static ffi_type af_ffi_S49 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S49_el };

static ffi_type *af_ffi_S50_el[] = {
    &af_ffi_S49,
    NULL
};
static ffi_type af_ffi_S50 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S50_el };

static ffi_type *af_ffi_S64_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S64 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S64_el };

static ffi_type *af_ffi_S67_el[] = {
    &ffi_type_uint16,
    &af_ffi_S64,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S67 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S67_el };

static ffi_type *af_ffi_S69_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint32,
    &af_ffi_S67,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S69 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S69_el };

static ffi_type *af_ffi_S71_el[] = {
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S71 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S71_el };

static ffi_type *af_ffi_S82_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S82 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S82_el };

static void af_emit_ffi_layout(void) {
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S11, af_off);
        printf("FL S11 %zu %u\n", (size_t)af_ffi_S11.size, (unsigned)af_ffi_S11.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S11.elements[af_i] != NULL) {
                printf("FO S11 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S11 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S25, af_off);
        printf("FL S25 %zu %u\n", (size_t)af_ffi_S25.size, (unsigned)af_ffi_S25.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S25.elements[af_i] != NULL) {
                printf("FO S25 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S25 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S31, af_off);
        printf("FL S31 %zu %u\n", (size_t)af_ffi_S31.size, (unsigned)af_ffi_S31.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S31.elements[af_i] != NULL) {
                printf("FO S31 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S31 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S41, af_off);
        printf("FL S41 %zu %u\n", (size_t)af_ffi_S41.size, (unsigned)af_ffi_S41.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S41.elements[af_i] != NULL) {
                printf("FO S41 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S41 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S48, af_off);
        printf("FL S48 %zu %u\n", (size_t)af_ffi_S48.size, (unsigned)af_ffi_S48.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S48.elements[af_i] != NULL) {
                printf("FO S48 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S48 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S71, af_off);
        printf("FL S71 %zu %u\n", (size_t)af_ffi_S71.size, (unsigned)af_ffi_S71.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S71.elements[af_i] != NULL) {
                printf("FO S71 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S71 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S82, af_off);
        printf("FL S82 %zu %u\n", (size_t)af_ffi_S82.size, (unsigned)af_ffi_S82.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S82.elements[af_i] != NULL) {
                printf("FO S82 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S82 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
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

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_S12.f_S5.f_A2[0], &af_b, 8); }
    { uint64_t af_b = 0x3fd0000000000000ULL; memcpy(&(*dst).f_S12.f_S5.f_A2[1], &af_b, 8); }
    { uint64_t af_b = 0x4038c00000000000ULL; memcpy(&(*dst).f_S12.f_S5.f_A2[2], &af_b, 8); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S12.f_S5.f_L3, &af_b, 1); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S12.f_S5.f_L4, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S12.f_A7[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S12.f_A7[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S12.f_A7[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_S12.f_L8, &af_b, 4); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_S12.f_S11.f_A10[0], &af_b, 4); }
    { uint64_t af_b = 0x3fd0000000000000ULL; memcpy(&(*dst).f_L13, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A17[0].f_L14, &af_b, 8); }
    { uint64_t af_b = 0x000000003e000000ULL; memcpy(&(*dst).f_A17[0].f_L15, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_A17[1].f_L14, &af_b, 8); }
    { uint64_t af_b = 0x0000000041420000ULL; memcpy(&(*dst).f_A17[1].f_L15, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A17[2].f_L14, &af_b, 8); }
    { uint64_t af_b = 0x0000000042010000ULL; memcpy(&(*dst).f_A17[2].f_L15, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A17[3].f_L14, &af_b, 8); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_A17[3].f_L15, &af_b, 4); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_L20, &af_b, 1); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_A23[0], &af_b, 8); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_A23[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L24, &af_b, 2); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_L26, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_L27, &af_b, 1); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_L28, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L29, &af_b, 4); }
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst).f_L30, &af_b, 8); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_S49.f_L32, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S49.f_S41.f_A34[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S49.f_S41.f_A34[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S49.f_S41.f_A34[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S49.f_S41.f_L35, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S49.f_S41.f_L36, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S49.f_S41.f_A38[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S49.f_S41.f_A40[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S49.f_L42, &af_b, 2); }
    { uint64_t af_b = 0x4020000000000000ULL; memcpy(&(*dst).f_S49.f_S48.f_A44[0], &af_b, 8); }
    { uint64_t af_b = 0x4030000000000000ULL; memcpy(&(*dst).f_S49.f_S48.f_A44[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S49.f_S48.f_A46[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S49.f_S48.f_A46[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S49.f_S48.f_A46[2], &af_b, 1); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_S49.f_S48.f_L47, &af_b, 4); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_A52[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_A52[1], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_L53, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S67.f_A55[0], &af_b, 2); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_S67.f_S64.f_L56, &af_b, 4); }
    { uint64_t af_b = 0x0000000043800000ULL; memcpy(&(*dst).f_S67.f_S64.f_L57, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_S67.f_S64.f_A59[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S67.f_S64.f_A59[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S67.f_S64.f_A59[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S67.f_S64.f_A59[3], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S67.f_S64.f_A61[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S67.f_S64.f_A63[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S67.f_S64.f_A63[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S67.f_S64.f_A63[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S67.f_S64.f_A63[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S67.f_A66[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_L68, &af_b, 4); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L70, &af_b, 1); }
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
    printf("AFCASE r777-022\n");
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
    af_argtypes[0] = &ffi_type_uint64;
    af_argtypes[1] = &af_ffi_S18;
    af_argtypes[2] = &ffi_type_float;
    af_argtypes[3] = &af_ffi_S21;
    af_argtypes[4] = &af_ffi_S25;
    af_argtypes[5] = &af_ffi_S31;
    af_argtypes[6] = &af_ffi_S50;
    af_argtypes[7] = &af_ffi_S69;
    af_argtypes[8] = &af_ffi_S71;
    af_argtypes[9] = NULL;
    ffi_type *af_rtype = &af_ffi_S82;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A73[0], 8); memcpy(&af_w, &af_exp.f_A73[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L72[0] path=RET/S82/A73[0]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A73[1], 8); memcpy(&af_w, &af_exp.f_A73[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L72[1] path=RET/S82/A73[1]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A73[2], 8); memcpy(&af_w, &af_exp.f_A73[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L72[2] path=RET/S82/A73[2]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A75[0], 8); memcpy(&af_w, &af_exp.f_A75[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L74[0] path=RET/S82/A75[0]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A75[1], 8); memcpy(&af_w, &af_exp.f_A75[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L74[1] path=RET/S82/A75[1]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A75[2], 8); memcpy(&af_w, &af_exp.f_A75[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L74[2] path=RET/S82/A75[2]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L76, 8); memcpy(&af_w, &af_exp.f_L76, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L76 path=RET/S82/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L77, 8); memcpy(&af_w, &af_exp.f_L77, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L77 path=RET/S82/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A79[0], 4); memcpy(&af_w, &af_exp.f_A79[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L78[0] path=RET/S82/A79[0]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A79[1], 4); memcpy(&af_w, &af_exp.f_A79[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L78[1] path=RET/S82/A79[1]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A79[2], 4); memcpy(&af_w, &af_exp.f_A79[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L78[2] path=RET/S82/A79[2]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A81[0], 4); memcpy(&af_w, &af_exp.f_A81[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L80[0] path=RET/S82/A81[0]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A81[1], 4); memcpy(&af_w, &af_exp.f_A81[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L80[1] path=RET/S82/A81[1]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A81[2], 4); memcpy(&af_w, &af_exp.f_A81[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L80[2] path=RET/S82/A81[2]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A81[3], 4); memcpy(&af_w, &af_exp.f_A81[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L80[3] path=RET/S82/A81[3]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wc_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_A2[0], 8); memcpy(&af_w, &af_wc_P1.v.f_S12.f_S5.f_A2[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=P1/S18/S12/S5/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_A2[1], 8); memcpy(&af_w, &af_wc_P1.v.f_S12.f_S5.f_A2[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[1] path=P1/S18/S12/S5/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_A2[2], 8); memcpy(&af_w, &af_wc_P1.v.f_S12.f_S5.f_A2[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[2] path=P1/S18/S12/S5/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_L3, 1); memcpy(&af_w, &af_wc_P1.v.f_S12.f_S5.f_L3, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P1/S18/S12/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_L4, 2); memcpy(&af_w, &af_wc_P1.v.f_S12.f_S5.f_L4, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P1/S18/S12/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_A7[0], 1); memcpy(&af_w, &af_wc_P1.v.f_S12.f_A7[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=P1/S18/S12/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_A7[1], 1); memcpy(&af_w, &af_wc_P1.v.f_S12.f_A7[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=P1/S18/S12/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_A7[2], 1); memcpy(&af_w, &af_wc_P1.v.f_S12.f_A7[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[2] path=P1/S18/S12/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_L8, 4); memcpy(&af_w, &af_wc_P1.v.f_S12.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P1/S18/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S11.f_A10[0], 4); memcpy(&af_w, &af_wc_P1.v.f_S12.f_S11.f_A10[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=P1/S18/S12/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L13, 8); memcpy(&af_w, &af_wc_P1.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P1/S18/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_L14, 8); memcpy(&af_w, &af_wc_P1.v.f_A17[0].f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=P1/S18/A17[0]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_L15, 4); memcpy(&af_w, &af_wc_P1.v.f_A17[0].f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[0] path=P1/S18/A17[0]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[1].f_L14, 8); memcpy(&af_w, &af_wc_P1.v.f_A17[1].f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=P1/S18/A17[1]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[1].f_L15, 4); memcpy(&af_w, &af_wc_P1.v.f_A17[1].f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[1] path=P1/S18/A17[1]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[2].f_L14, 8); memcpy(&af_w, &af_wc_P1.v.f_A17[2].f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[2] path=P1/S18/A17[2]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[2].f_L15, 4); memcpy(&af_w, &af_wc_P1.v.f_A17[2].f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[2] path=P1/S18/A17[2]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[3].f_L14, 8); memcpy(&af_w, &af_wc_P1.v.f_A17[3].f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[3] path=P1/S18/A17[3]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[3].f_L15, 4); memcpy(&af_w, &af_wc_P1.v.f_A17[3].f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[3] path=P1/S18/A17[3]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 4); memcpy(&af_w, &af_wc_P2.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=P2/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L20, 1); memcpy(&af_w, &af_wc_P3.v.f_L20, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=P3/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A23[0], 8); memcpy(&af_w, &af_wc_P4.v.f_A23[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=P4/S25/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A23[1], 8); memcpy(&af_w, &af_wc_P4.v.f_A23[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[1] path=P4/S25/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L24, 2); memcpy(&af_w, &af_wc_P4.v.f_L24, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=P4/S25/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L26, 1); memcpy(&af_w, &af_wc_P5.v.f_L26, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P5/S31/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L27, 1); memcpy(&af_w, &af_wc_P5.v.f_L27, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P5/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L28, 2); memcpy(&af_w, &af_wc_P5.v.f_L28, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=P5/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L29, 4); memcpy(&af_w, &af_wc_P5.v.f_L29, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P5/S31/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L30, 8); memcpy(&af_w, &af_wc_P5.v.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=P5/S31/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_L32, 4); memcpy(&af_w, &af_wc_P6.v.f_S49.f_L32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P6/S50/S49/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A34[0], 2); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S41.f_A34[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[0] path=P6/S50/S49/S41/A34[0]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A34[1], 2); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S41.f_A34[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[1] path=P6/S50/S49/S41/A34[1]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A34[2], 2); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S41.f_A34[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[2] path=P6/S50/S49/S41/A34[2]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_L35, 8); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S41.f_L35, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P6/S50/S49/S41/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_L36, 2); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S41.f_L36, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36 path=P6/S50/S49/S41/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A38[0], 1); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S41.f_A38[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=P6/S50/S49/S41/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A40[0], 4); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S41.f_A40[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39[0] path=P6/S50/S49/S41/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_L42, 2); memcpy(&af_w, &af_wc_P6.v.f_S49.f_L42, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=P6/S50/S49/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A44[0], 8); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S48.f_A44[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=P6/S50/S49/S48/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A44[1], 8); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S48.f_A44[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[1] path=P6/S50/S49/S48/A44[1]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A46[0], 1); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S48.f_A46[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0] path=P6/S50/S49/S48/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A46[1], 1); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S48.f_A46[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[1] path=P6/S50/S49/S48/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A46[2], 1); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S48.f_A46[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[2] path=P6/S50/S49/S48/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_L47, 4); memcpy(&af_w, &af_wc_P6.v.f_S49.f_S48.f_L47, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=P6/S50/S49/S48/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A52[0], 4); memcpy(&af_w, &af_wc_P7.v.f_A52[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0] path=P7/S69/A52[0]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A52[1], 4); memcpy(&af_w, &af_wc_P7.v.f_A52[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[1] path=P7/S69/A52[1]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L53, 4); memcpy(&af_w, &af_wc_P7.v.f_L53, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53 path=P7/S69/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_A55[0], 2); memcpy(&af_w, &af_wc_P7.v.f_S67.f_A55[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=P7/S69/S67/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_L56, 4); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_L56, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=P7/S69/S67/S64/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_L57, 4); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_L57, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57 path=P7/S69/S67/S64/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A59[0], 2); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A59[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[0] path=P7/S69/S67/S64/A59[0]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A59[1], 2); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A59[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[1] path=P7/S69/S67/S64/A59[1]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A59[2], 2); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A59[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[2] path=P7/S69/S67/S64/A59[2]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A59[3], 2); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A59[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[3] path=P7/S69/S67/S64/A59[3]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A61[0], 4); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A61[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60[0] path=P7/S69/S67/S64/A61[0]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A63[0], 1); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A63[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[0] path=P7/S69/S67/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A63[1], 1); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A63[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[1] path=P7/S69/S67/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A63[2], 1); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A63[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[2] path=P7/S69/S67/S64/A63[2]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A63[3], 1); memcpy(&af_w, &af_wc_P7.v.f_S67.f_S64.f_A63[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[3] path=P7/S69/S67/S64/A63[3]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_A66[0], 1); memcpy(&af_w, &af_wc_P7.v.f_S67.f_A66[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[0] path=P7/S69/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L68, 4); memcpy(&af_w, &af_wc_P7.v.f_L68, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L68 path=P7/S69/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L70, 1); memcpy(&af_w, &af_wc_P8.v.f_L70, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L70 path=P8/S71/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_S5.f_A2[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_A2[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=preserve:P1/S18/S12/S5/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_S5.f_A2[1], 8); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_A2[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[1] path=preserve:P1/S18/S12/S5/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_S5.f_A2[2], 8); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_A2[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[2] path=preserve:P1/S18/S12/S5/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_S5.f_L3, 1); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_L3, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P1/S18/S12/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_S5.f_L4, 2); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_L4, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P1/S18/S12/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_A7[0], 1); memcpy(&af_w, &af_wp_P1.v.f_S12.f_A7[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=preserve:P1/S18/S12/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_A7[1], 1); memcpy(&af_w, &af_wp_P1.v.f_S12.f_A7[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=preserve:P1/S18/S12/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_A7[2], 1); memcpy(&af_w, &af_wp_P1.v.f_S12.f_A7[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[2] path=preserve:P1/S18/S12/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_L8, 4); memcpy(&af_w, &af_wp_P1.v.f_S12.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P1/S18/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S12.f_S11.f_A10[0], 4); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S11.f_A10[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=preserve:P1/S18/S12/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L13, 8); memcpy(&af_w, &af_wp_P1.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P1/S18/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[0].f_L14, 8); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=preserve:P1/S18/A17[0]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[0].f_L15, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[0] path=preserve:P1/S18/A17[0]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[1].f_L14, 8); memcpy(&af_w, &af_wp_P1.v.f_A17[1].f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=preserve:P1/S18/A17[1]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[1].f_L15, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[1].f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[1] path=preserve:P1/S18/A17[1]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[2].f_L14, 8); memcpy(&af_w, &af_wp_P1.v.f_A17[2].f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[2] path=preserve:P1/S18/A17[2]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[2].f_L15, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[2].f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[2] path=preserve:P1/S18/A17[2]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[3].f_L14, 8); memcpy(&af_w, &af_wp_P1.v.f_A17[3].f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[3] path=preserve:P1/S18/A17[3]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A17[3].f_L15, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[3].f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[3] path=preserve:P1/S18/A17[3]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 4); memcpy(&af_w, &af_wp_P2.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=preserve:P2/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L20, 1); memcpy(&af_w, &af_wp_P3.v.f_L20, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=preserve:P3/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A23[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A23[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=preserve:P4/S25/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A23[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A23[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[1] path=preserve:P4/S25/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L24, 2); memcpy(&af_w, &af_wp_P4.v.f_L24, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=preserve:P4/S25/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L26, 1); memcpy(&af_w, &af_wp_P5.v.f_L26, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P5/S31/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L27, 1); memcpy(&af_w, &af_wp_P5.v.f_L27, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P5/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L28, 2); memcpy(&af_w, &af_wp_P5.v.f_L28, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=preserve:P5/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L29, 4); memcpy(&af_w, &af_wp_P5.v.f_L29, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P5/S31/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L30, 8); memcpy(&af_w, &af_wp_P5.v.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=preserve:P5/S31/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_L32, 4); memcpy(&af_w, &af_wp_P6.v.f_S49.f_L32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P6/S50/S49/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S41.f_A34[0], 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A34[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[0] path=preserve:P6/S50/S49/S41/A34[0]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S41.f_A34[1], 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A34[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[1] path=preserve:P6/S50/S49/S41/A34[1]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S41.f_A34[2], 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A34[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[2] path=preserve:P6/S50/S49/S41/A34[2]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S41.f_L35, 8); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_L35, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P6/S50/S49/S41/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S41.f_L36, 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_L36, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36 path=preserve:P6/S50/S49/S41/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S41.f_A38[0], 1); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A38[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=preserve:P6/S50/S49/S41/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S41.f_A40[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A40[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39[0] path=preserve:P6/S50/S49/S41/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_L42, 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_L42, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=preserve:P6/S50/S49/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S48.f_A44[0], 8); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A44[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=preserve:P6/S50/S49/S48/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S48.f_A44[1], 8); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A44[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[1] path=preserve:P6/S50/S49/S48/A44[1]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S48.f_A46[0], 1); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A46[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0] path=preserve:P6/S50/S49/S48/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S48.f_A46[1], 1); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A46[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[1] path=preserve:P6/S50/S49/S48/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S48.f_A46[2], 1); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A46[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[2] path=preserve:P6/S50/S49/S48/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S49.f_S48.f_L47, 4); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_L47, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=preserve:P6/S50/S49/S48/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A52[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A52[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0] path=preserve:P7/S69/A52[0]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A52[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A52[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[1] path=preserve:P7/S69/A52[1]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_L53, 4); memcpy(&af_w, &af_wp_P7.v.f_L53, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53 path=preserve:P7/S69/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_A55[0], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_A55[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=preserve:P7/S69/S67/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_L56, 4); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_L56, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=preserve:P7/S69/S67/S64/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_L57, 4); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_L57, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57 path=preserve:P7/S69/S67/S64/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A59[0], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A59[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[0] path=preserve:P7/S69/S67/S64/A59[0]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A59[1], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A59[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[1] path=preserve:P7/S69/S67/S64/A59[1]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A59[2], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A59[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[2] path=preserve:P7/S69/S67/S64/A59[2]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A59[3], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A59[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[3] path=preserve:P7/S69/S67/S64/A59[3]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A61[0], 4); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A61[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60[0] path=preserve:P7/S69/S67/S64/A61[0]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A63[0], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A63[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[0] path=preserve:P7/S69/S67/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A63[1], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A63[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[1] path=preserve:P7/S69/S67/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A63[2], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A63[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[2] path=preserve:P7/S69/S67/S64/A63[2]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_S64.f_A63[3], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A63[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[3] path=preserve:P7/S69/S67/S64/A63[3]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S67.f_A66[0], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_A66[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[0] path=preserve:P7/S69/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_L68, 4); memcpy(&af_w, &af_wp_P7.v.f_L68, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L68 path=preserve:P7/S69/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L70, 1); memcpy(&af_w, &af_wp_P8.v.f_L70, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L70 path=preserve:P8/S71/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A73[0], 8); memcpy(&af_w, &af_exp.f_A73[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L72[0] path=RET/S82/A73[0]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A73[1], 8); memcpy(&af_w, &af_exp.f_A73[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L72[1] path=RET/S82/A73[1]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A73[2], 8); memcpy(&af_w, &af_exp.f_A73[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L72[2] path=RET/S82/A73[2]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[0], 8); memcpy(&af_w, &af_exp.f_A75[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L74[0] path=RET/S82/A75[0]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[1], 8); memcpy(&af_w, &af_exp.f_A75[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L74[1] path=RET/S82/A75[1]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[2], 8); memcpy(&af_w, &af_exp.f_A75[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L74[2] path=RET/S82/A75[2]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L76, 8); memcpy(&af_w, &af_exp.f_L76, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L76 path=RET/S82/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L77, 8); memcpy(&af_w, &af_exp.f_L77, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L77 path=RET/S82/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A79[0], 4); memcpy(&af_w, &af_exp.f_A79[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L78[0] path=RET/S82/A79[0]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A79[1], 4); memcpy(&af_w, &af_exp.f_A79[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L78[1] path=RET/S82/A79[1]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A79[2], 4); memcpy(&af_w, &af_exp.f_A79[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L78[2] path=RET/S82/A79[2]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A81[0], 4); memcpy(&af_w, &af_exp.f_A81[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L80[0] path=RET/S82/A81[0]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A81[1], 4); memcpy(&af_w, &af_exp.f_A81[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L80[1] path=RET/S82/A81[1]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A81[2], 4); memcpy(&af_w, &af_exp.f_A81[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L80[2] path=RET/S82/A81[2]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A81[3], 4); memcpy(&af_w, &af_exp.f_A81[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L80[3] path=RET/S82/A81[3]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wl_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_A2[0], 8); memcpy(&af_w, &af_wl_P1.v.f_S12.f_S5.f_A2[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=P1/S18/S12/S5/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_A2[1], 8); memcpy(&af_w, &af_wl_P1.v.f_S12.f_S5.f_A2[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[1] path=P1/S18/S12/S5/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_A2[2], 8); memcpy(&af_w, &af_wl_P1.v.f_S12.f_S5.f_A2[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[2] path=P1/S18/S12/S5/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_L3, 1); memcpy(&af_w, &af_wl_P1.v.f_S12.f_S5.f_L3, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P1/S18/S12/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S5.f_L4, 2); memcpy(&af_w, &af_wl_P1.v.f_S12.f_S5.f_L4, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P1/S18/S12/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_A7[0], 1); memcpy(&af_w, &af_wl_P1.v.f_S12.f_A7[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=P1/S18/S12/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_A7[1], 1); memcpy(&af_w, &af_wl_P1.v.f_S12.f_A7[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=P1/S18/S12/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_A7[2], 1); memcpy(&af_w, &af_wl_P1.v.f_S12.f_A7[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[2] path=P1/S18/S12/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_L8, 4); memcpy(&af_w, &af_wl_P1.v.f_S12.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P1/S18/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S12.f_S11.f_A10[0], 4); memcpy(&af_w, &af_wl_P1.v.f_S12.f_S11.f_A10[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=P1/S18/S12/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L13, 8); memcpy(&af_w, &af_wl_P1.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P1/S18/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_L14, 8); memcpy(&af_w, &af_wl_P1.v.f_A17[0].f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=P1/S18/A17[0]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[0].f_L15, 4); memcpy(&af_w, &af_wl_P1.v.f_A17[0].f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[0] path=P1/S18/A17[0]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[1].f_L14, 8); memcpy(&af_w, &af_wl_P1.v.f_A17[1].f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=P1/S18/A17[1]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[1].f_L15, 4); memcpy(&af_w, &af_wl_P1.v.f_A17[1].f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[1] path=P1/S18/A17[1]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[2].f_L14, 8); memcpy(&af_w, &af_wl_P1.v.f_A17[2].f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[2] path=P1/S18/A17[2]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[2].f_L15, 4); memcpy(&af_w, &af_wl_P1.v.f_A17[2].f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[2] path=P1/S18/A17[2]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[3].f_L14, 8); memcpy(&af_w, &af_wl_P1.v.f_A17[3].f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[3] path=P1/S18/A17[3]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A17[3].f_L15, 4); memcpy(&af_w, &af_wl_P1.v.f_A17[3].f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[3] path=P1/S18/A17[3]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 4); memcpy(&af_w, &af_wl_P2.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=P2/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L20, 1); memcpy(&af_w, &af_wl_P3.v.f_L20, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=P3/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A23[0], 8); memcpy(&af_w, &af_wl_P4.v.f_A23[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=P4/S25/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A23[1], 8); memcpy(&af_w, &af_wl_P4.v.f_A23[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[1] path=P4/S25/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L24, 2); memcpy(&af_w, &af_wl_P4.v.f_L24, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=P4/S25/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L26, 1); memcpy(&af_w, &af_wl_P5.v.f_L26, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P5/S31/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L27, 1); memcpy(&af_w, &af_wl_P5.v.f_L27, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P5/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L28, 2); memcpy(&af_w, &af_wl_P5.v.f_L28, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=P5/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L29, 4); memcpy(&af_w, &af_wl_P5.v.f_L29, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P5/S31/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L30, 8); memcpy(&af_w, &af_wl_P5.v.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=P5/S31/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_L32, 4); memcpy(&af_w, &af_wl_P6.v.f_S49.f_L32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P6/S50/S49/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A34[0], 2); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S41.f_A34[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[0] path=P6/S50/S49/S41/A34[0]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A34[1], 2); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S41.f_A34[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[1] path=P6/S50/S49/S41/A34[1]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A34[2], 2); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S41.f_A34[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[2] path=P6/S50/S49/S41/A34[2]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_L35, 8); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S41.f_L35, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P6/S50/S49/S41/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_L36, 2); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S41.f_L36, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36 path=P6/S50/S49/S41/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A38[0], 1); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S41.f_A38[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=P6/S50/S49/S41/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S41.f_A40[0], 4); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S41.f_A40[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39[0] path=P6/S50/S49/S41/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_L42, 2); memcpy(&af_w, &af_wl_P6.v.f_S49.f_L42, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=P6/S50/S49/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A44[0], 8); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S48.f_A44[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=P6/S50/S49/S48/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A44[1], 8); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S48.f_A44[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[1] path=P6/S50/S49/S48/A44[1]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A46[0], 1); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S48.f_A46[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0] path=P6/S50/S49/S48/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A46[1], 1); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S48.f_A46[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[1] path=P6/S50/S49/S48/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_A46[2], 1); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S48.f_A46[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[2] path=P6/S50/S49/S48/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S49.f_S48.f_L47, 4); memcpy(&af_w, &af_wl_P6.v.f_S49.f_S48.f_L47, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=P6/S50/S49/S48/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A52[0], 4); memcpy(&af_w, &af_wl_P7.v.f_A52[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0] path=P7/S69/A52[0]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A52[1], 4); memcpy(&af_w, &af_wl_P7.v.f_A52[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[1] path=P7/S69/A52[1]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L53, 4); memcpy(&af_w, &af_wl_P7.v.f_L53, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53 path=P7/S69/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_A55[0], 2); memcpy(&af_w, &af_wl_P7.v.f_S67.f_A55[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=P7/S69/S67/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_L56, 4); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_L56, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=P7/S69/S67/S64/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_L57, 4); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_L57, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57 path=P7/S69/S67/S64/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A59[0], 2); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A59[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[0] path=P7/S69/S67/S64/A59[0]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A59[1], 2); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A59[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[1] path=P7/S69/S67/S64/A59[1]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A59[2], 2); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A59[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[2] path=P7/S69/S67/S64/A59[2]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A59[3], 2); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A59[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[3] path=P7/S69/S67/S64/A59[3]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A61[0], 4); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A61[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60[0] path=P7/S69/S67/S64/A61[0]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A63[0], 1); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A63[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[0] path=P7/S69/S67/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A63[1], 1); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A63[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[1] path=P7/S69/S67/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A63[2], 1); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A63[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[2] path=P7/S69/S67/S64/A63[2]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_S64.f_A63[3], 1); memcpy(&af_w, &af_wl_P7.v.f_S67.f_S64.f_A63[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[3] path=P7/S69/S67/S64/A63[3]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S67.f_A66[0], 1); memcpy(&af_w, &af_wl_P7.v.f_S67.f_A66[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[0] path=P7/S69/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L68, 4); memcpy(&af_w, &af_wl_P7.v.f_L68, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L68 path=P7/S69/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L70, 1); memcpy(&af_w, &af_wl_P8.v.f_L70, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L70 path=P8/S71/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_S5.f_A2[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_A2[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=preserve-closure:P1/S18/S12/S5/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_S5.f_A2[1], 8); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_A2[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[1] path=preserve-closure:P1/S18/S12/S5/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_S5.f_A2[2], 8); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_A2[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[2] path=preserve-closure:P1/S18/S12/S5/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_S5.f_L3, 1); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_L3, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P1/S18/S12/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_S5.f_L4, 2); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S5.f_L4, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P1/S18/S12/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_A7[0], 1); memcpy(&af_w, &af_wp_P1.v.f_S12.f_A7[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=preserve-closure:P1/S18/S12/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_A7[1], 1); memcpy(&af_w, &af_wp_P1.v.f_S12.f_A7[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=preserve-closure:P1/S18/S12/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_A7[2], 1); memcpy(&af_w, &af_wp_P1.v.f_S12.f_A7[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[2] path=preserve-closure:P1/S18/S12/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_L8, 4); memcpy(&af_w, &af_wp_P1.v.f_S12.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P1/S18/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S12.f_S11.f_A10[0], 4); memcpy(&af_w, &af_wp_P1.v.f_S12.f_S11.f_A10[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=preserve-closure:P1/S18/S12/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L13, 8); memcpy(&af_w, &af_wp_P1.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P1/S18/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[0].f_L14, 8); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=preserve-closure:P1/S18/A17[0]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[0].f_L15, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[0].f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[0] path=preserve-closure:P1/S18/A17[0]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[1].f_L14, 8); memcpy(&af_w, &af_wp_P1.v.f_A17[1].f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=preserve-closure:P1/S18/A17[1]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[1].f_L15, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[1].f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[1] path=preserve-closure:P1/S18/A17[1]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[2].f_L14, 8); memcpy(&af_w, &af_wp_P1.v.f_A17[2].f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[2] path=preserve-closure:P1/S18/A17[2]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[2].f_L15, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[2].f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[2] path=preserve-closure:P1/S18/A17[2]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[3].f_L14, 8); memcpy(&af_w, &af_wp_P1.v.f_A17[3].f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[3] path=preserve-closure:P1/S18/A17[3]/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A17[3].f_L15, 4); memcpy(&af_w, &af_wp_P1.v.f_A17[3].f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[3] path=preserve-closure:P1/S18/A17[3]/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 4); memcpy(&af_w, &af_wp_P2.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=preserve-closure:P2/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L20, 1); memcpy(&af_w, &af_wp_P3.v.f_L20, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=preserve-closure:P3/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A23[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A23[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=preserve-closure:P4/S25/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A23[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A23[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[1] path=preserve-closure:P4/S25/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L24, 2); memcpy(&af_w, &af_wp_P4.v.f_L24, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=preserve-closure:P4/S25/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L26, 1); memcpy(&af_w, &af_wp_P5.v.f_L26, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P5/S31/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L27, 1); memcpy(&af_w, &af_wp_P5.v.f_L27, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P5/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L28, 2); memcpy(&af_w, &af_wp_P5.v.f_L28, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=preserve-closure:P5/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L29, 4); memcpy(&af_w, &af_wp_P5.v.f_L29, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P5/S31/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L30, 8); memcpy(&af_w, &af_wp_P5.v.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=preserve-closure:P5/S31/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_L32, 4); memcpy(&af_w, &af_wp_P6.v.f_S49.f_L32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P6/S50/S49/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S41.f_A34[0], 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A34[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[0] path=preserve-closure:P6/S50/S49/S41/A34[0]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S41.f_A34[1], 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A34[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[1] path=preserve-closure:P6/S50/S49/S41/A34[1]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S41.f_A34[2], 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A34[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[2] path=preserve-closure:P6/S50/S49/S41/A34[2]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S41.f_L35, 8); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_L35, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P6/S50/S49/S41/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S41.f_L36, 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_L36, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36 path=preserve-closure:P6/S50/S49/S41/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S41.f_A38[0], 1); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A38[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=preserve-closure:P6/S50/S49/S41/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S41.f_A40[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S41.f_A40[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39[0] path=preserve-closure:P6/S50/S49/S41/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_L42, 2); memcpy(&af_w, &af_wp_P6.v.f_S49.f_L42, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=preserve-closure:P6/S50/S49/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S48.f_A44[0], 8); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A44[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=preserve-closure:P6/S50/S49/S48/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S48.f_A44[1], 8); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A44[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[1] path=preserve-closure:P6/S50/S49/S48/A44[1]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S48.f_A46[0], 1); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A46[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0] path=preserve-closure:P6/S50/S49/S48/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S48.f_A46[1], 1); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A46[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[1] path=preserve-closure:P6/S50/S49/S48/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S48.f_A46[2], 1); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_A46[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[2] path=preserve-closure:P6/S50/S49/S48/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S49.f_S48.f_L47, 4); memcpy(&af_w, &af_wp_P6.v.f_S49.f_S48.f_L47, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=preserve-closure:P6/S50/S49/S48/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A52[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A52[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0] path=preserve-closure:P7/S69/A52[0]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A52[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A52[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[1] path=preserve-closure:P7/S69/A52[1]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_L53, 4); memcpy(&af_w, &af_wp_P7.v.f_L53, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53 path=preserve-closure:P7/S69/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_A55[0], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_A55[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=preserve-closure:P7/S69/S67/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_L56, 4); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_L56, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=preserve-closure:P7/S69/S67/S64/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_L57, 4); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_L57, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57 path=preserve-closure:P7/S69/S67/S64/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A59[0], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A59[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[0] path=preserve-closure:P7/S69/S67/S64/A59[0]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A59[1], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A59[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[1] path=preserve-closure:P7/S69/S67/S64/A59[1]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A59[2], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A59[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[2] path=preserve-closure:P7/S69/S67/S64/A59[2]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A59[3], 2); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A59[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[3] path=preserve-closure:P7/S69/S67/S64/A59[3]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A61[0], 4); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A61[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60[0] path=preserve-closure:P7/S69/S67/S64/A61[0]/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A63[0], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A63[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[0] path=preserve-closure:P7/S69/S67/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A63[1], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A63[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[1] path=preserve-closure:P7/S69/S67/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A63[2], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A63[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[2] path=preserve-closure:P7/S69/S67/S64/A63[2]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_S64.f_A63[3], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_S64.f_A63[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[3] path=preserve-closure:P7/S69/S67/S64/A63[3]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S67.f_A66[0], 1); memcpy(&af_w, &af_wp_P7.v.f_S67.f_A66[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[0] path=preserve-closure:P7/S69/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_L68, 4); memcpy(&af_w, &af_wp_P7.v.f_L68, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L68 path=preserve-closure:P7/S69/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L70, 1); memcpy(&af_w, &af_wp_P8.v.f_L70, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L70 path=preserve-closure:P8/S71/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A73[0], 8); memcpy(&af_w, &af_exp.f_A73[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L72[0] path=RET/S82/A73[0]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A73[1], 8); memcpy(&af_w, &af_exp.f_A73[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L72[1] path=RET/S82/A73[1]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A73[2], 8); memcpy(&af_w, &af_exp.f_A73[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L72[2] path=RET/S82/A73[2]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A75[0], 8); memcpy(&af_w, &af_exp.f_A75[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L74[0] path=RET/S82/A75[0]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A75[1], 8); memcpy(&af_w, &af_exp.f_A75[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L74[1] path=RET/S82/A75[1]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A75[2], 8); memcpy(&af_w, &af_exp.f_A75[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L74[2] path=RET/S82/A75[2]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L76, 8); memcpy(&af_w, &af_exp.f_L76, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L76 path=RET/S82/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L77, 8); memcpy(&af_w, &af_exp.f_L77, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L77 path=RET/S82/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A79[0], 4); memcpy(&af_w, &af_exp.f_A79[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L78[0] path=RET/S82/A79[0]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A79[1], 4); memcpy(&af_w, &af_exp.f_A79[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L78[1] path=RET/S82/A79[1]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A79[2], 4); memcpy(&af_w, &af_exp.f_A79[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L78[2] path=RET/S82/A79[2]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A81[0], 4); memcpy(&af_w, &af_exp.f_A81[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L80[0] path=RET/S82/A81[0]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A81[1], 4); memcpy(&af_w, &af_exp.f_A81[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L80[1] path=RET/S82/A81[1]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A81[2], 4); memcpy(&af_w, &af_exp.f_A81[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L80[2] path=RET/S82/A81[2]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A81[3], 4); memcpy(&af_w, &af_exp.f_A81[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L80[3] path=RET/S82/A81[3]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A73[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A73[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L72[0] path=cross:RET/S82/A73[0]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A73[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A73[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L72[1] path=cross:RET/S82/A73[1]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A73[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A73[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L72[2] path=cross:RET/S82/A73[2]/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A75[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L74[0] path=cross:RET/S82/A75[0]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A75[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L74[1] path=cross:RET/S82/A75[1]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A75[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L74[2] path=cross:RET/S82/A75[2]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L76, 8); memcpy(&af_w, &af_rc_cl.v.f_L76, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L76 path=cross:RET/S82/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L77, 8); memcpy(&af_w, &af_rc_cl.v.f_L77, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L77 path=cross:RET/S82/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A79[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A79[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L78[0] path=cross:RET/S82/A79[0]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A79[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A79[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L78[1] path=cross:RET/S82/A79[1]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A79[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A79[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L78[2] path=cross:RET/S82/A79[2]/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A81[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A81[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L80[0] path=cross:RET/S82/A81[0]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A81[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A81[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L80[1] path=cross:RET/S82/A81[1]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A81[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A81[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L80[2] path=cross:RET/S82/A81[2]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A81[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A81[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L80[3] path=cross:RET/S82/A81[3]/L80 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
