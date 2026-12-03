/* AUTO-GENERATED two-direction oracle worker for case r999001-035. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10);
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

static ffi_type *af_ffi_S7_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S7 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S7_el };

static ffi_type *af_ffi_S12_el[] = {
    &ffi_type_uint64,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S12 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S12_el };

static ffi_type *af_ffi_S16_el[] = {
    &ffi_type_double,
    &af_ffi_S7,
    &af_ffi_S7,
    &af_ffi_S7,
    &af_ffi_S7,
    &ffi_type_uint16,
    &af_ffi_S12,
    &af_ffi_S12,
    &af_ffi_S12,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S16 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S16_el };

static ffi_type *af_ffi_S22_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S22 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S22_el };

static ffi_type *af_ffi_S34_el[] = {
    &ffi_type_sint32,
    &ffi_type_double,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S34 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S34_el };

static ffi_type *af_ffi_S38_el[] = {
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S38 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S38_el };

static ffi_type *af_ffi_S40_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint16,
    &af_ffi_S34,
    &af_ffi_S38,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S40 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S40_el };

static ffi_type *af_ffi_S41_el[] = {
    &af_ffi_S22,
    &ffi_type_sint8,
    &ffi_type_float,
    &af_ffi_S40,
    NULL
};
static ffi_type af_ffi_S41 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S41_el };

static ffi_type *af_ffi_S45_el[] = {
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S45 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S45_el };

static ffi_type *af_ffi_S48_el[] = {
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S48 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S48_el };

static ffi_type *af_ffi_S51_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S51 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S51_el };

static ffi_type *af_ffi_S59_el[] = {
    &ffi_type_float,
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_sint8,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S59 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S59_el };

static ffi_type *af_ffi_S65_el[] = {
    &ffi_type_uint16,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S65 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S65_el };

static ffi_type *af_ffi_S70_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S70 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S70_el };

static ffi_type *af_ffi_S75_el[] = {
    &af_ffi_S70,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S75 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S75_el };

static ffi_type *af_ffi_S76_el[] = {
    &af_ffi_S59,
    &af_ffi_S65,
    &af_ffi_S65,
    &af_ffi_S75,
    NULL
};
static ffi_type af_ffi_S76 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S76_el };

static ffi_type *af_ffi_S87_el[] = {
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
    NULL
};
static ffi_type af_ffi_S87 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S87_el };

static void af_emit_ffi_layout(void) {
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S45, af_off);
        printf("FL S45 %zu %u\n", (size_t)af_ffi_S45.size, (unsigned)af_ffi_S45.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S45.elements[af_i] != NULL) {
                printf("FO S45 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S45 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S76, af_off);
        printf("FL S76 %zu %u\n", (size_t)af_ffi_S76.size, (unsigned)af_ffi_S76.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S76.elements[af_i] != NULL) {
                printf("FO S76 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S76 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S59, af_off);
        printf("FL S59 %zu %u\n", (size_t)af_ffi_S59.size, (unsigned)af_ffi_S59.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S59.elements[af_i] != NULL) {
                printf("FO S59 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S59 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S75, af_off);
        printf("FL S75 %zu %u\n", (size_t)af_ffi_S75.size, (unsigned)af_ffi_S75.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S75.elements[af_i] != NULL) {
                printf("FO S75 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S75 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S70, af_off);
        printf("FL S70 %zu %u\n", (size_t)af_ffi_S70.size, (unsigned)af_ffi_S70.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S70.elements[af_i] != NULL) {
                printf("FO S70 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S70 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S87, af_off);
        printf("FL S87 %zu %u\n", (size_t)af_ffi_S87.size, (unsigned)af_ffi_S87.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S87.elements[af_i] != NULL) {
                printf("FO S87 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S87 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    af_R_t af_r;
    af_r.f_A78[0] = (uint64_t)(p_P2.f_A13[2].f_L10);
    af_r.f_A78[1] = (uint64_t)(p_P2.f_A15[1]);
    af_r.f_A78[2] = (uint64_t)((p_P3.f_S40.f_S34.f_L28) + (p_P10.f_A66[1].f_A62[0]));
    af_r.f_A80[0] = (double)(p_P10.f_A66[0].f_A62[2]);
    af_r.f_A80[1] = (double)((p_P9.f_A50[1]) + (1));
    af_r.f_L81 = (uint64_t)((p_P3.f_S40.f_L25) + (p_P10.f_A66[1].f_A62[2]));
    af_r.f_L82 = (double)((p_P7) + (p_P10.f_A66[0].f_A62[3]));
    af_r.f_A84[0] = (float)((p_P10.f_S75.f_S70.f_A68[0]) + (p_P10.f_S59.f_L53));
    af_r.f_A84[1] = (float)((p_P10.f_S75.f_A74[0]) + (3));
    af_r.f_A84[2] = (float)((p_P2.f_A13[0].f_L10) + (1));
    af_r.f_A84[3] = (float)(p_P2.f_A15[3]);
    af_r.f_A86[0] = (int32_t)(p_P2.f_A13[1].f_L10);
    af_r.f_A86[1] = (int32_t)(p_P2.f_A8[0].f_A4[1]);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x4038c00000000000ULL; memcpy(&(*dst).f_L2, &af_b, 8); }
    { uint64_t af_b = 0x403fa00000000000ULL; memcpy(&(*dst).f_A8[0].f_A4[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A8[0].f_A4[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A8[0].f_A6[0], &af_b, 1); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_A8[1].f_A4[0], &af_b, 8); }
    { uint64_t af_b = 0x401f000000000000ULL; memcpy(&(*dst).f_A8[1].f_A4[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A8[1].f_A6[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A8[2].f_A4[0], &af_b, 8); }
    { uint64_t af_b = 0x3fd0000000000000ULL; memcpy(&(*dst).f_A8[2].f_A4[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A8[2].f_A6[0], &af_b, 1); }
    { uint64_t af_b = 0x3fd0000000000000ULL; memcpy(&(*dst).f_A8[3].f_A4[0], &af_b, 8); }
    { uint64_t af_b = 0x4070000000000000ULL; memcpy(&(*dst).f_A8[3].f_A4[1], &af_b, 8); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A8[3].f_A6[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_L9, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A13[0].f_L10, &af_b, 8); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A13[0].f_L11, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_A13[1].f_L10, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A13[1].f_L11, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_A13[2].f_L10, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A13[2].f_L11, &af_b, 4); }
    { uint64_t af_b = 0x000000003e800000ULL; memcpy(&(*dst).f_A15[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_A15[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_A15[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A15[3], &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S22.f_A18[0], &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S22.f_A18[1], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S22.f_A18[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S22.f_L19, &af_b, 4); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S22.f_A21[0], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S22.f_A21[1], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S22.f_A21[2], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_S22.f_A21[3], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L23, &af_b, 1); }
    { uint64_t af_b = 0x0000000043800000ULL; memcpy(&(*dst).f_L24, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S40.f_L25, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S40.f_L26, &af_b, 2); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_S40.f_S34.f_L27, &af_b, 4); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_S40.f_S34.f_L28, &af_b, 8); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S40.f_S34.f_A30[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S40.f_S34.f_A30[1], &af_b, 4); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S40.f_S34.f_L31, &af_b, 2); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_S40.f_S34.f_A33[0], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S40.f_S34.f_A33[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_S40.f_S38.f_L35, &af_b, 4); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S40.f_S38.f_A37[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_S40.f_S38.f_A37[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S40.f_S38.f_A37[2], &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S40.f_L39, &af_b, 2); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x4040200000000000ULL; memcpy(&(*dst).f_L44, &af_b, 8); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_L47, &af_b, 8); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A50[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A50[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A50[2], &af_b, 1); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_S59.f_L52, &af_b, 4); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_S59.f_L53, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S59.f_A55[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S59.f_A57[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S59.f_L58, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A66[0].f_L60, &af_b, 2); }
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_A66[0].f_A62[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000041420000ULL; memcpy(&(*dst).f_A66[0].f_A62[1], &af_b, 4); }
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_A66[0].f_A62[2], &af_b, 4); }
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_A66[0].f_A62[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A66[0].f_A64[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A66[1].f_L60, &af_b, 2); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_A66[1].f_A62[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_A66[1].f_A62[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_A66[1].f_A62[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000041420000ULL; memcpy(&(*dst).f_A66[1].f_A62[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A66[1].f_A64[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S75.f_S70.f_A68[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S75.f_S70.f_A68[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S75.f_S70.f_A68[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_S75.f_S70.f_L69, &af_b, 2); }
    { uint64_t af_b = 0x4040000000000000ULL; memcpy(&(*dst).f_S75.f_L71, &af_b, 8); }
    { uint64_t af_b = 0xc008000000000000ULL; memcpy(&(*dst).f_S75.f_L72, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S75.f_A74[0], &af_b, 2); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9, p_P10);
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
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4, l_P5, l_P6, l_P7, l_P8, l_P9, l_P10);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9, p_P10);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r999001-035\n");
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
    af_load_P9(&af_wc_P9.v);
    af_load_P9(&af_wl_P9.v);
    af_load_P9(&af_wp_P9.v);
    af_load_P10(&af_wc_P10.v);
    af_load_P10(&af_wl_P10.v);
    af_load_P10(&af_wp_P10.v);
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
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &ffi_type_double;
    af_argtypes[1] = &ffi_type_uint16;
    af_argtypes[2] = &af_ffi_S16;
    af_argtypes[3] = &af_ffi_S41;
    af_argtypes[4] = &ffi_type_float;
    af_argtypes[5] = &ffi_type_double;
    af_argtypes[6] = &af_ffi_S45;
    af_argtypes[7] = &ffi_type_sint32;
    af_argtypes[8] = &af_ffi_S48;
    af_argtypes[9] = &af_ffi_S51;
    af_argtypes[10] = &af_ffi_S76;
    af_argtypes[11] = NULL;
    ffi_type *af_rtype = &af_ffi_S87;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 11, af_rtype, af_argtypes);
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
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v, af_wp_P10.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v, af_wp_P10.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A78[0], 8); memcpy(&af_w, &af_exp.f_A78[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L77[0] path=RET/S87/A78[0]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A78[1], 8); memcpy(&af_w, &af_exp.f_A78[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L77[1] path=RET/S87/A78[1]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A78[2], 8); memcpy(&af_w, &af_exp.f_A78[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L77[2] path=RET/S87/A78[2]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A80[0], 8); memcpy(&af_w, &af_exp.f_A80[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L79[0] path=RET/S87/A80[0]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A80[1], 8); memcpy(&af_w, &af_exp.f_A80[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L79[1] path=RET/S87/A80[1]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L81, 8); memcpy(&af_w, &af_exp.f_L81, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L81 path=RET/S87/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L82, 8); memcpy(&af_w, &af_exp.f_L82, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L82 path=RET/S87/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A84[0], 4); memcpy(&af_w, &af_exp.f_A84[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L83[0] path=RET/S87/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A84[1], 4); memcpy(&af_w, &af_exp.f_A84[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L83[1] path=RET/S87/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A84[2], 4); memcpy(&af_w, &af_exp.f_A84[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L83[2] path=RET/S87/A84[2]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A84[3], 4); memcpy(&af_w, &af_exp.f_A84[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L83[3] path=RET/S87/A84[3]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A86[0], 4); memcpy(&af_w, &af_exp.f_A86[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L85[0] path=RET/S87/A86[0]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A86[1], 4); memcpy(&af_w, &af_exp.f_A86[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L85[1] path=RET/S87/A86[1]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    af_check_guard(af_wc_P9.g0, af_guard_magic("arg:P9:call:g0"), "call", "arg:P9:call:g0", &n_call);
    af_check_guard(af_wc_P9.g1, af_guard_magic("arg:P9:call:g1"), "call", "arg:P9:call:g1", &n_call);
    af_check_guard(af_wc_P10.g0, af_guard_magic("arg:P10:call:g0"), "call", "arg:P10:call:g0", &n_call);
    af_check_guard(af_wc_P10.g1, af_guard_magic("arg:P10:call:g1"), "call", "arg:P10:call:g1", &n_call);
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wc_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 2); memcpy(&af_w, &af_wc_P1.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L2, 8); memcpy(&af_w, &af_wc_P2.v.f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P2/S16/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[0].f_A4[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A8[0].f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][0] path=P2/S16/A8[0]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[0].f_A4[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A8[0].f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][1] path=P2/S16/A8[0]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[0].f_A6[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A8[0].f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0][0] path=P2/S16/A8[0]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[1].f_A4[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A8[1].f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][0] path=P2/S16/A8[1]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[1].f_A4[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A8[1].f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][1] path=P2/S16/A8[1]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[1].f_A6[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A8[1].f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1][0] path=P2/S16/A8[1]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[2].f_A4[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A8[2].f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][0] path=P2/S16/A8[2]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[2].f_A4[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A8[2].f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][1] path=P2/S16/A8[2]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[2].f_A6[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A8[2].f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2][0] path=P2/S16/A8[2]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[3].f_A4[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A8[3].f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][0] path=P2/S16/A8[3]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[3].f_A4[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A8[3].f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][1] path=P2/S16/A8[3]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[3].f_A6[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A8[3].f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[3][0] path=P2/S16/A8[3]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L9, 2); memcpy(&af_w, &af_wc_P2.v.f_L9, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=P2/S16/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[0].f_L10, 8); memcpy(&af_w, &af_wc_P2.v.f_A13[0].f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0] path=P2/S16/A13[0]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[0].f_L11, 4); memcpy(&af_w, &af_wc_P2.v.f_A13[0].f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=P2/S16/A13[0]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[1].f_L10, 8); memcpy(&af_w, &af_wc_P2.v.f_A13[1].f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1] path=P2/S16/A13[1]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[1].f_L11, 4); memcpy(&af_w, &af_wc_P2.v.f_A13[1].f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=P2/S16/A13[1]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[2].f_L10, 8); memcpy(&af_w, &af_wc_P2.v.f_A13[2].f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2] path=P2/S16/A13[2]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[2].f_L11, 4); memcpy(&af_w, &af_wc_P2.v.f_A13[2].f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[2] path=P2/S16/A13[2]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A15[0], 4); memcpy(&af_w, &af_wc_P2.v.f_A15[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=P2/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A15[1], 4); memcpy(&af_w, &af_wc_P2.v.f_A15[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=P2/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A15[2], 4); memcpy(&af_w, &af_wc_P2.v.f_A15[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[2] path=P2/S16/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A15[3], 4); memcpy(&af_w, &af_wc_P2.v.f_A15[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[3] path=P2/S16/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A18[0], 2); memcpy(&af_w, &af_wc_P3.v.f_S22.f_A18[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0] path=P3/S41/S22/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A18[1], 2); memcpy(&af_w, &af_wc_P3.v.f_S22.f_A18[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[1] path=P3/S41/S22/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A18[2], 2); memcpy(&af_w, &af_wc_P3.v.f_S22.f_A18[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[2] path=P3/S41/S22/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_L19, 4); memcpy(&af_w, &af_wc_P3.v.f_S22.f_L19, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=P3/S41/S22/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A21[0], 8); memcpy(&af_w, &af_wc_P3.v.f_S22.f_A21[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0] path=P3/S41/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A21[1], 8); memcpy(&af_w, &af_wc_P3.v.f_S22.f_A21[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[1] path=P3/S41/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A21[2], 8); memcpy(&af_w, &af_wc_P3.v.f_S22.f_A21[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[2] path=P3/S41/S22/A21[2]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A21[3], 8); memcpy(&af_w, &af_wc_P3.v.f_S22.f_A21[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[3] path=P3/S41/S22/A21[3]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L23, 1); memcpy(&af_w, &af_wc_P3.v.f_L23, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=P3/S41/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L24, 4); memcpy(&af_w, &af_wc_P3.v.f_L24, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=P3/S41/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_L25, 8); memcpy(&af_w, &af_wc_P3.v.f_S40.f_L25, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P3/S41/S40/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_L26, 2); memcpy(&af_w, &af_wc_P3.v.f_S40.f_L26, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P3/S41/S40/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_L27, 4); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S34.f_L27, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P3/S41/S40/S34/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_L28, 8); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S34.f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=P3/S41/S40/S34/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_A30[0], 4); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S34.f_A30[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0] path=P3/S41/S40/S34/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_A30[1], 4); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S34.f_A30[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1] path=P3/S41/S40/S34/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_L31, 2); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S34.f_L31, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=P3/S41/S40/S34/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_A33[0], 8); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S34.f_A33[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0] path=P3/S41/S40/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_A33[1], 8); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S34.f_A33[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[1] path=P3/S41/S40/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S38.f_L35, 4); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S38.f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P3/S41/S40/S38/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S38.f_A37[0], 2); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S38.f_A37[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=P3/S41/S40/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S38.f_A37[1], 2); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S38.f_A37[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[1] path=P3/S41/S40/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S38.f_A37[2], 2); memcpy(&af_w, &af_wc_P3.v.f_S40.f_S38.f_A37[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[2] path=P3/S41/S40/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_L39, 2); memcpy(&af_w, &af_wc_P3.v.f_S40.f_L39, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=P3/S41/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wc_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=P4/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 8); memcpy(&af_w, &af_wc_P5.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=P5/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L44, 8); memcpy(&af_w, &af_wc_P6.v.f_L44, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=P6/S45/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 4); memcpy(&af_w, &af_wc_P7.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46 path=P7/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L47, 8); memcpy(&af_w, &af_wc_P8.v.f_L47, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=P8/S48/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A50[0], 1); memcpy(&af_w, &af_wc_P9.v.f_A50[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[0] path=P9/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A50[1], 1); memcpy(&af_w, &af_wc_P9.v.f_A50[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[1] path=P9/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A50[2], 1); memcpy(&af_w, &af_wc_P9.v.f_A50[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[2] path=P9/S51/A50[2]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_L52, 4); memcpy(&af_w, &af_wc_P10.v.f_S59.f_L52, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=P10/S76/S59/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_L53, 8); memcpy(&af_w, &af_wc_P10.v.f_S59.f_L53, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53 path=P10/S76/S59/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_A55[0], 8); memcpy(&af_w, &af_wc_P10.v.f_S59.f_A55[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=P10/S76/S59/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_A57[0], 1); memcpy(&af_w, &af_wc_P10.v.f_S59.f_A57[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[0] path=P10/S76/S59/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_L58, 4); memcpy(&af_w, &af_wc_P10.v.f_S59.f_L58, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=P10/S76/S59/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_L60, 2); memcpy(&af_w, &af_wc_P10.v.f_A66[0].f_L60, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60[0] path=P10/S76/A66[0]/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A62[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[0].f_A62[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0][0] path=P10/S76/A66[0]/S65/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A62[1], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[0].f_A62[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0][1] path=P10/S76/A66[0]/S65/A62[1]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A62[2], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[0].f_A62[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0][2] path=P10/S76/A66[0]/S65/A62[2]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A62[3], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[0].f_A62[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0][3] path=P10/S76/A66[0]/S65/A62[3]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A64[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[0].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0][0] path=P10/S76/A66[0]/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_L60, 2); memcpy(&af_w, &af_wc_P10.v.f_A66[1].f_L60, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60[1] path=P10/S76/A66[1]/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A62[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[1].f_A62[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[1][0] path=P10/S76/A66[1]/S65/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A62[1], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[1].f_A62[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[1][1] path=P10/S76/A66[1]/S65/A62[1]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A62[2], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[1].f_A62[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[1][2] path=P10/S76/A66[1]/S65/A62[2]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A62[3], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[1].f_A62[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[1][3] path=P10/S76/A66[1]/S65/A62[3]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A64[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A66[1].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1][0] path=P10/S76/A66[1]/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_S70.f_A68[0], 1); memcpy(&af_w, &af_wc_P10.v.f_S75.f_S70.f_A68[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67[0] path=P10/S76/S75/S70/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_S70.f_A68[1], 1); memcpy(&af_w, &af_wc_P10.v.f_S75.f_S70.f_A68[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67[1] path=P10/S76/S75/S70/A68[1]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_S70.f_A68[2], 1); memcpy(&af_w, &af_wc_P10.v.f_S75.f_S70.f_A68[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67[2] path=P10/S76/S75/S70/A68[2]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_S70.f_L69, 2); memcpy(&af_w, &af_wc_P10.v.f_S75.f_S70.f_L69, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=P10/S76/S75/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_L71, 8); memcpy(&af_w, &af_wc_P10.v.f_S75.f_L71, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71 path=P10/S76/S75/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_L72, 8); memcpy(&af_w, &af_wc_P10.v.f_S75.f_L72, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L72 path=P10/S76/S75/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_A74[0], 2); memcpy(&af_w, &af_wc_P10.v.f_S75.f_A74[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[0] path=P10/S76/S75/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 2); memcpy(&af_w, &af_wp_P1.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L2, 8); memcpy(&af_w, &af_wp_P2.v.f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P2/S16/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[0].f_A4[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[0].f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][0] path=preserve:P2/S16/A8[0]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[0].f_A4[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[0].f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][1] path=preserve:P2/S16/A8[0]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[0].f_A6[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A8[0].f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0][0] path=preserve:P2/S16/A8[0]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[1].f_A4[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[1].f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][0] path=preserve:P2/S16/A8[1]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[1].f_A4[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[1].f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][1] path=preserve:P2/S16/A8[1]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[1].f_A6[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A8[1].f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1][0] path=preserve:P2/S16/A8[1]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[2].f_A4[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[2].f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][0] path=preserve:P2/S16/A8[2]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[2].f_A4[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[2].f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][1] path=preserve:P2/S16/A8[2]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[2].f_A6[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A8[2].f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2][0] path=preserve:P2/S16/A8[2]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[3].f_A4[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[3].f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][0] path=preserve:P2/S16/A8[3]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[3].f_A4[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[3].f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][1] path=preserve:P2/S16/A8[3]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A8[3].f_A6[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A8[3].f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[3][0] path=preserve:P2/S16/A8[3]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L9, 2); memcpy(&af_w, &af_wp_P2.v.f_L9, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=preserve:P2/S16/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A13[0].f_L10, 8); memcpy(&af_w, &af_wp_P2.v.f_A13[0].f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0] path=preserve:P2/S16/A13[0]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A13[0].f_L11, 4); memcpy(&af_w, &af_wp_P2.v.f_A13[0].f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=preserve:P2/S16/A13[0]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A13[1].f_L10, 8); memcpy(&af_w, &af_wp_P2.v.f_A13[1].f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1] path=preserve:P2/S16/A13[1]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A13[1].f_L11, 4); memcpy(&af_w, &af_wp_P2.v.f_A13[1].f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=preserve:P2/S16/A13[1]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A13[2].f_L10, 8); memcpy(&af_w, &af_wp_P2.v.f_A13[2].f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2] path=preserve:P2/S16/A13[2]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A13[2].f_L11, 4); memcpy(&af_w, &af_wp_P2.v.f_A13[2].f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[2] path=preserve:P2/S16/A13[2]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A15[0], 4); memcpy(&af_w, &af_wp_P2.v.f_A15[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=preserve:P2/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A15[1], 4); memcpy(&af_w, &af_wp_P2.v.f_A15[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=preserve:P2/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A15[2], 4); memcpy(&af_w, &af_wp_P2.v.f_A15[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[2] path=preserve:P2/S16/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A15[3], 4); memcpy(&af_w, &af_wp_P2.v.f_A15[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[3] path=preserve:P2/S16/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S22.f_A18[0], 2); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A18[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0] path=preserve:P3/S41/S22/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S22.f_A18[1], 2); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A18[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[1] path=preserve:P3/S41/S22/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S22.f_A18[2], 2); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A18[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[2] path=preserve:P3/S41/S22/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S22.f_L19, 4); memcpy(&af_w, &af_wp_P3.v.f_S22.f_L19, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=preserve:P3/S41/S22/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S22.f_A21[0], 8); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A21[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0] path=preserve:P3/S41/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S22.f_A21[1], 8); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A21[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[1] path=preserve:P3/S41/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S22.f_A21[2], 8); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A21[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[2] path=preserve:P3/S41/S22/A21[2]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S22.f_A21[3], 8); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A21[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[3] path=preserve:P3/S41/S22/A21[3]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L23, 1); memcpy(&af_w, &af_wp_P3.v.f_L23, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=preserve:P3/S41/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L24, 4); memcpy(&af_w, &af_wp_P3.v.f_L24, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=preserve:P3/S41/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_L25, 8); memcpy(&af_w, &af_wp_P3.v.f_S40.f_L25, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P3/S41/S40/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_L26, 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_L26, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P3/S41/S40/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S34.f_L27, 4); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_L27, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P3/S41/S40/S34/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S34.f_L28, 8); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=preserve:P3/S41/S40/S34/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S34.f_A30[0], 4); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_A30[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0] path=preserve:P3/S41/S40/S34/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S34.f_A30[1], 4); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_A30[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1] path=preserve:P3/S41/S40/S34/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S34.f_L31, 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_L31, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=preserve:P3/S41/S40/S34/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S34.f_A33[0], 8); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_A33[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0] path=preserve:P3/S41/S40/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S34.f_A33[1], 8); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_A33[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[1] path=preserve:P3/S41/S40/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S38.f_L35, 4); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S38.f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P3/S41/S40/S38/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S38.f_A37[0], 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S38.f_A37[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=preserve:P3/S41/S40/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S38.f_A37[1], 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S38.f_A37[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[1] path=preserve:P3/S41/S40/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_S38.f_A37[2], 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S38.f_A37[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[2] path=preserve:P3/S41/S40/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S40.f_L39, 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_L39, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=preserve:P3/S41/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=preserve:P4/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v, 8); memcpy(&af_w, &af_wp_P5.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=preserve:P5/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L44, 8); memcpy(&af_w, &af_wp_P6.v.f_L44, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=preserve:P6/S45/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 4); memcpy(&af_w, &af_wp_P7.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46 path=preserve:P7/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L47, 8); memcpy(&af_w, &af_wp_P8.v.f_L47, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=preserve:P8/S48/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A50[0], 1); memcpy(&af_w, &af_wp_P9.v.f_A50[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[0] path=preserve:P9/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A50[1], 1); memcpy(&af_w, &af_wp_P9.v.f_A50[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[1] path=preserve:P9/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A50[2], 1); memcpy(&af_w, &af_wp_P9.v.f_A50[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[2] path=preserve:P9/S51/A50[2]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S59.f_L52, 4); memcpy(&af_w, &af_wp_P10.v.f_S59.f_L52, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=preserve:P10/S76/S59/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S59.f_L53, 8); memcpy(&af_w, &af_wp_P10.v.f_S59.f_L53, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53 path=preserve:P10/S76/S59/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S59.f_A55[0], 8); memcpy(&af_w, &af_wp_P10.v.f_S59.f_A55[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=preserve:P10/S76/S59/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S59.f_A57[0], 1); memcpy(&af_w, &af_wp_P10.v.f_S59.f_A57[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[0] path=preserve:P10/S76/S59/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S59.f_L58, 4); memcpy(&af_w, &af_wp_P10.v.f_S59.f_L58, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=preserve:P10/S76/S59/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[0].f_L60, 2); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_L60, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60[0] path=preserve:P10/S76/A66[0]/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[0].f_A62[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A62[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0][0] path=preserve:P10/S76/A66[0]/S65/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[0].f_A62[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A62[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0][1] path=preserve:P10/S76/A66[0]/S65/A62[1]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[0].f_A62[2], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A62[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0][2] path=preserve:P10/S76/A66[0]/S65/A62[2]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[0].f_A62[3], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A62[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0][3] path=preserve:P10/S76/A66[0]/S65/A62[3]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[0].f_A64[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0][0] path=preserve:P10/S76/A66[0]/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[1].f_L60, 2); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_L60, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60[1] path=preserve:P10/S76/A66[1]/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[1].f_A62[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A62[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[1][0] path=preserve:P10/S76/A66[1]/S65/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[1].f_A62[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A62[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[1][1] path=preserve:P10/S76/A66[1]/S65/A62[1]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[1].f_A62[2], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A62[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[1][2] path=preserve:P10/S76/A66[1]/S65/A62[2]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[1].f_A62[3], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A62[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[1][3] path=preserve:P10/S76/A66[1]/S65/A62[3]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[1].f_A64[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1][0] path=preserve:P10/S76/A66[1]/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S75.f_S70.f_A68[0], 1); memcpy(&af_w, &af_wp_P10.v.f_S75.f_S70.f_A68[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67[0] path=preserve:P10/S76/S75/S70/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S75.f_S70.f_A68[1], 1); memcpy(&af_w, &af_wp_P10.v.f_S75.f_S70.f_A68[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67[1] path=preserve:P10/S76/S75/S70/A68[1]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S75.f_S70.f_A68[2], 1); memcpy(&af_w, &af_wp_P10.v.f_S75.f_S70.f_A68[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67[2] path=preserve:P10/S76/S75/S70/A68[2]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S75.f_S70.f_L69, 2); memcpy(&af_w, &af_wp_P10.v.f_S75.f_S70.f_L69, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=preserve:P10/S76/S75/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S75.f_L71, 8); memcpy(&af_w, &af_wp_P10.v.f_S75.f_L71, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71 path=preserve:P10/S76/S75/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S75.f_L72, 8); memcpy(&af_w, &af_wp_P10.v.f_S75.f_L72, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L72 path=preserve:P10/S76/S75/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S75.f_A74[0], 2); memcpy(&af_w, &af_wp_P10.v.f_S75.f_A74[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[0] path=preserve:P10/S76/S75/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A78[0], 8); memcpy(&af_w, &af_exp.f_A78[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L77[0] path=RET/S87/A78[0]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A78[1], 8); memcpy(&af_w, &af_exp.f_A78[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L77[1] path=RET/S87/A78[1]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A78[2], 8); memcpy(&af_w, &af_exp.f_A78[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L77[2] path=RET/S87/A78[2]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A80[0], 8); memcpy(&af_w, &af_exp.f_A80[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L79[0] path=RET/S87/A80[0]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A80[1], 8); memcpy(&af_w, &af_exp.f_A80[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L79[1] path=RET/S87/A80[1]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L81, 8); memcpy(&af_w, &af_exp.f_L81, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L81 path=RET/S87/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L82, 8); memcpy(&af_w, &af_exp.f_L82, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L82 path=RET/S87/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[0], 4); memcpy(&af_w, &af_exp.f_A84[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L83[0] path=RET/S87/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[1], 4); memcpy(&af_w, &af_exp.f_A84[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L83[1] path=RET/S87/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[2], 4); memcpy(&af_w, &af_exp.f_A84[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L83[2] path=RET/S87/A84[2]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[3], 4); memcpy(&af_w, &af_exp.f_A84[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L83[3] path=RET/S87/A84[3]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A86[0], 4); memcpy(&af_w, &af_exp.f_A86[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L85[0] path=RET/S87/A86[0]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A86[1], 4); memcpy(&af_w, &af_exp.f_A86[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L85[1] path=RET/S87/A86[1]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v, af_wl_P5.v, af_wl_P6.v, af_wl_P7.v, af_wl_P8.v, af_wl_P9.v, af_wl_P10.v);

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
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wl_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 2); memcpy(&af_w, &af_wl_P1.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L2, 8); memcpy(&af_w, &af_wl_P2.v.f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P2/S16/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[0].f_A4[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A8[0].f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][0] path=P2/S16/A8[0]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[0].f_A4[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A8[0].f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][1] path=P2/S16/A8[0]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[0].f_A6[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A8[0].f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0][0] path=P2/S16/A8[0]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[1].f_A4[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A8[1].f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][0] path=P2/S16/A8[1]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[1].f_A4[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A8[1].f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][1] path=P2/S16/A8[1]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[1].f_A6[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A8[1].f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1][0] path=P2/S16/A8[1]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[2].f_A4[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A8[2].f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][0] path=P2/S16/A8[2]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[2].f_A4[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A8[2].f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][1] path=P2/S16/A8[2]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[2].f_A6[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A8[2].f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2][0] path=P2/S16/A8[2]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[3].f_A4[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A8[3].f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][0] path=P2/S16/A8[3]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[3].f_A4[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A8[3].f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][1] path=P2/S16/A8[3]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A8[3].f_A6[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A8[3].f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[3][0] path=P2/S16/A8[3]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L9, 2); memcpy(&af_w, &af_wl_P2.v.f_L9, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=P2/S16/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[0].f_L10, 8); memcpy(&af_w, &af_wl_P2.v.f_A13[0].f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0] path=P2/S16/A13[0]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[0].f_L11, 4); memcpy(&af_w, &af_wl_P2.v.f_A13[0].f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=P2/S16/A13[0]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[1].f_L10, 8); memcpy(&af_w, &af_wl_P2.v.f_A13[1].f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1] path=P2/S16/A13[1]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[1].f_L11, 4); memcpy(&af_w, &af_wl_P2.v.f_A13[1].f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=P2/S16/A13[1]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[2].f_L10, 8); memcpy(&af_w, &af_wl_P2.v.f_A13[2].f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2] path=P2/S16/A13[2]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A13[2].f_L11, 4); memcpy(&af_w, &af_wl_P2.v.f_A13[2].f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[2] path=P2/S16/A13[2]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A15[0], 4); memcpy(&af_w, &af_wl_P2.v.f_A15[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=P2/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A15[1], 4); memcpy(&af_w, &af_wl_P2.v.f_A15[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=P2/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A15[2], 4); memcpy(&af_w, &af_wl_P2.v.f_A15[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[2] path=P2/S16/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A15[3], 4); memcpy(&af_w, &af_wl_P2.v.f_A15[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[3] path=P2/S16/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A18[0], 2); memcpy(&af_w, &af_wl_P3.v.f_S22.f_A18[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0] path=P3/S41/S22/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A18[1], 2); memcpy(&af_w, &af_wl_P3.v.f_S22.f_A18[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[1] path=P3/S41/S22/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A18[2], 2); memcpy(&af_w, &af_wl_P3.v.f_S22.f_A18[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[2] path=P3/S41/S22/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_L19, 4); memcpy(&af_w, &af_wl_P3.v.f_S22.f_L19, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=P3/S41/S22/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A21[0], 8); memcpy(&af_w, &af_wl_P3.v.f_S22.f_A21[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0] path=P3/S41/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A21[1], 8); memcpy(&af_w, &af_wl_P3.v.f_S22.f_A21[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[1] path=P3/S41/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A21[2], 8); memcpy(&af_w, &af_wl_P3.v.f_S22.f_A21[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[2] path=P3/S41/S22/A21[2]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S22.f_A21[3], 8); memcpy(&af_w, &af_wl_P3.v.f_S22.f_A21[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[3] path=P3/S41/S22/A21[3]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L23, 1); memcpy(&af_w, &af_wl_P3.v.f_L23, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=P3/S41/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L24, 4); memcpy(&af_w, &af_wl_P3.v.f_L24, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=P3/S41/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_L25, 8); memcpy(&af_w, &af_wl_P3.v.f_S40.f_L25, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P3/S41/S40/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_L26, 2); memcpy(&af_w, &af_wl_P3.v.f_S40.f_L26, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P3/S41/S40/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_L27, 4); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S34.f_L27, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P3/S41/S40/S34/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_L28, 8); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S34.f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=P3/S41/S40/S34/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_A30[0], 4); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S34.f_A30[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0] path=P3/S41/S40/S34/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_A30[1], 4); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S34.f_A30[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1] path=P3/S41/S40/S34/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_L31, 2); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S34.f_L31, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=P3/S41/S40/S34/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_A33[0], 8); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S34.f_A33[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0] path=P3/S41/S40/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S34.f_A33[1], 8); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S34.f_A33[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[1] path=P3/S41/S40/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S38.f_L35, 4); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S38.f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P3/S41/S40/S38/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S38.f_A37[0], 2); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S38.f_A37[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=P3/S41/S40/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S38.f_A37[1], 2); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S38.f_A37[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[1] path=P3/S41/S40/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_S38.f_A37[2], 2); memcpy(&af_w, &af_wl_P3.v.f_S40.f_S38.f_A37[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[2] path=P3/S41/S40/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S40.f_L39, 2); memcpy(&af_w, &af_wl_P3.v.f_S40.f_L39, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=P3/S41/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wl_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=P4/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 8); memcpy(&af_w, &af_wl_P5.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=P5/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L44, 8); memcpy(&af_w, &af_wl_P6.v.f_L44, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=P6/S45/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 4); memcpy(&af_w, &af_wl_P7.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46 path=P7/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L47, 8); memcpy(&af_w, &af_wl_P8.v.f_L47, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=P8/S48/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A50[0], 1); memcpy(&af_w, &af_wl_P9.v.f_A50[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[0] path=P9/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A50[1], 1); memcpy(&af_w, &af_wl_P9.v.f_A50[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[1] path=P9/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A50[2], 1); memcpy(&af_w, &af_wl_P9.v.f_A50[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[2] path=P9/S51/A50[2]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_L52, 4); memcpy(&af_w, &af_wl_P10.v.f_S59.f_L52, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=P10/S76/S59/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_L53, 8); memcpy(&af_w, &af_wl_P10.v.f_S59.f_L53, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53 path=P10/S76/S59/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_A55[0], 8); memcpy(&af_w, &af_wl_P10.v.f_S59.f_A55[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=P10/S76/S59/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_A57[0], 1); memcpy(&af_w, &af_wl_P10.v.f_S59.f_A57[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[0] path=P10/S76/S59/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S59.f_L58, 4); memcpy(&af_w, &af_wl_P10.v.f_S59.f_L58, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=P10/S76/S59/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_L60, 2); memcpy(&af_w, &af_wl_P10.v.f_A66[0].f_L60, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60[0] path=P10/S76/A66[0]/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A62[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[0].f_A62[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0][0] path=P10/S76/A66[0]/S65/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A62[1], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[0].f_A62[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0][1] path=P10/S76/A66[0]/S65/A62[1]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A62[2], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[0].f_A62[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0][2] path=P10/S76/A66[0]/S65/A62[2]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A62[3], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[0].f_A62[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0][3] path=P10/S76/A66[0]/S65/A62[3]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0].f_A64[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[0].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0][0] path=P10/S76/A66[0]/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_L60, 2); memcpy(&af_w, &af_wl_P10.v.f_A66[1].f_L60, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60[1] path=P10/S76/A66[1]/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A62[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[1].f_A62[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[1][0] path=P10/S76/A66[1]/S65/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A62[1], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[1].f_A62[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[1][1] path=P10/S76/A66[1]/S65/A62[1]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A62[2], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[1].f_A62[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[1][2] path=P10/S76/A66[1]/S65/A62[2]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A62[3], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[1].f_A62[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[1][3] path=P10/S76/A66[1]/S65/A62[3]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1].f_A64[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A66[1].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1][0] path=P10/S76/A66[1]/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_S70.f_A68[0], 1); memcpy(&af_w, &af_wl_P10.v.f_S75.f_S70.f_A68[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67[0] path=P10/S76/S75/S70/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_S70.f_A68[1], 1); memcpy(&af_w, &af_wl_P10.v.f_S75.f_S70.f_A68[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67[1] path=P10/S76/S75/S70/A68[1]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_S70.f_A68[2], 1); memcpy(&af_w, &af_wl_P10.v.f_S75.f_S70.f_A68[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67[2] path=P10/S76/S75/S70/A68[2]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_S70.f_L69, 2); memcpy(&af_w, &af_wl_P10.v.f_S75.f_S70.f_L69, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=P10/S76/S75/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_L71, 8); memcpy(&af_w, &af_wl_P10.v.f_S75.f_L71, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71 path=P10/S76/S75/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_L72, 8); memcpy(&af_w, &af_wl_P10.v.f_S75.f_L72, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L72 path=P10/S76/S75/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S75.f_A74[0], 2); memcpy(&af_w, &af_wl_P10.v.f_S75.f_A74[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[0] path=P10/S76/S75/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 2); memcpy(&af_w, &af_wp_P1.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L2, 8); memcpy(&af_w, &af_wp_P2.v.f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P2/S16/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[0].f_A4[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[0].f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][0] path=preserve-closure:P2/S16/A8[0]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[0].f_A4[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[0].f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][1] path=preserve-closure:P2/S16/A8[0]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[0].f_A6[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A8[0].f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0][0] path=preserve-closure:P2/S16/A8[0]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[1].f_A4[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[1].f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][0] path=preserve-closure:P2/S16/A8[1]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[1].f_A4[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[1].f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][1] path=preserve-closure:P2/S16/A8[1]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[1].f_A6[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A8[1].f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1][0] path=preserve-closure:P2/S16/A8[1]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[2].f_A4[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[2].f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][0] path=preserve-closure:P2/S16/A8[2]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[2].f_A4[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[2].f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][1] path=preserve-closure:P2/S16/A8[2]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[2].f_A6[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A8[2].f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2][0] path=preserve-closure:P2/S16/A8[2]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[3].f_A4[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[3].f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][0] path=preserve-closure:P2/S16/A8[3]/S7/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[3].f_A4[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A8[3].f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][1] path=preserve-closure:P2/S16/A8[3]/S7/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A8[3].f_A6[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A8[3].f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[3][0] path=preserve-closure:P2/S16/A8[3]/S7/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L9, 2); memcpy(&af_w, &af_wp_P2.v.f_L9, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=preserve-closure:P2/S16/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A13[0].f_L10, 8); memcpy(&af_w, &af_wp_P2.v.f_A13[0].f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0] path=preserve-closure:P2/S16/A13[0]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A13[0].f_L11, 4); memcpy(&af_w, &af_wp_P2.v.f_A13[0].f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=preserve-closure:P2/S16/A13[0]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A13[1].f_L10, 8); memcpy(&af_w, &af_wp_P2.v.f_A13[1].f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1] path=preserve-closure:P2/S16/A13[1]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A13[1].f_L11, 4); memcpy(&af_w, &af_wp_P2.v.f_A13[1].f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=preserve-closure:P2/S16/A13[1]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A13[2].f_L10, 8); memcpy(&af_w, &af_wp_P2.v.f_A13[2].f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2] path=preserve-closure:P2/S16/A13[2]/S12/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A13[2].f_L11, 4); memcpy(&af_w, &af_wp_P2.v.f_A13[2].f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[2] path=preserve-closure:P2/S16/A13[2]/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A15[0], 4); memcpy(&af_w, &af_wp_P2.v.f_A15[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=preserve-closure:P2/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A15[1], 4); memcpy(&af_w, &af_wp_P2.v.f_A15[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=preserve-closure:P2/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A15[2], 4); memcpy(&af_w, &af_wp_P2.v.f_A15[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[2] path=preserve-closure:P2/S16/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A15[3], 4); memcpy(&af_w, &af_wp_P2.v.f_A15[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[3] path=preserve-closure:P2/S16/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S22.f_A18[0], 2); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A18[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0] path=preserve-closure:P3/S41/S22/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S22.f_A18[1], 2); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A18[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[1] path=preserve-closure:P3/S41/S22/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S22.f_A18[2], 2); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A18[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[2] path=preserve-closure:P3/S41/S22/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S22.f_L19, 4); memcpy(&af_w, &af_wp_P3.v.f_S22.f_L19, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=preserve-closure:P3/S41/S22/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S22.f_A21[0], 8); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A21[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0] path=preserve-closure:P3/S41/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S22.f_A21[1], 8); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A21[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[1] path=preserve-closure:P3/S41/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S22.f_A21[2], 8); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A21[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[2] path=preserve-closure:P3/S41/S22/A21[2]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S22.f_A21[3], 8); memcpy(&af_w, &af_wp_P3.v.f_S22.f_A21[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[3] path=preserve-closure:P3/S41/S22/A21[3]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L23, 1); memcpy(&af_w, &af_wp_P3.v.f_L23, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=preserve-closure:P3/S41/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L24, 4); memcpy(&af_w, &af_wp_P3.v.f_L24, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=preserve-closure:P3/S41/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_L25, 8); memcpy(&af_w, &af_wp_P3.v.f_S40.f_L25, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P3/S41/S40/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_L26, 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_L26, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P3/S41/S40/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S34.f_L27, 4); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_L27, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P3/S41/S40/S34/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S34.f_L28, 8); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=preserve-closure:P3/S41/S40/S34/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S34.f_A30[0], 4); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_A30[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0] path=preserve-closure:P3/S41/S40/S34/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S34.f_A30[1], 4); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_A30[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1] path=preserve-closure:P3/S41/S40/S34/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S34.f_L31, 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_L31, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=preserve-closure:P3/S41/S40/S34/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S34.f_A33[0], 8); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_A33[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0] path=preserve-closure:P3/S41/S40/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S34.f_A33[1], 8); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S34.f_A33[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[1] path=preserve-closure:P3/S41/S40/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S38.f_L35, 4); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S38.f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P3/S41/S40/S38/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S38.f_A37[0], 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S38.f_A37[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=preserve-closure:P3/S41/S40/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S38.f_A37[1], 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S38.f_A37[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[1] path=preserve-closure:P3/S41/S40/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_S38.f_A37[2], 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_S38.f_A37[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[2] path=preserve-closure:P3/S41/S40/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S40.f_L39, 2); memcpy(&af_w, &af_wp_P3.v.f_S40.f_L39, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=preserve-closure:P3/S41/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=preserve-closure:P4/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v, 8); memcpy(&af_w, &af_wp_P5.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=preserve-closure:P5/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L44, 8); memcpy(&af_w, &af_wp_P6.v.f_L44, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=preserve-closure:P6/S45/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 4); memcpy(&af_w, &af_wp_P7.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46 path=preserve-closure:P7/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L47, 8); memcpy(&af_w, &af_wp_P8.v.f_L47, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=preserve-closure:P8/S48/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A50[0], 1); memcpy(&af_w, &af_wp_P9.v.f_A50[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[0] path=preserve-closure:P9/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A50[1], 1); memcpy(&af_w, &af_wp_P9.v.f_A50[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[1] path=preserve-closure:P9/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A50[2], 1); memcpy(&af_w, &af_wp_P9.v.f_A50[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[2] path=preserve-closure:P9/S51/A50[2]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S59.f_L52, 4); memcpy(&af_w, &af_wp_P10.v.f_S59.f_L52, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=preserve-closure:P10/S76/S59/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S59.f_L53, 8); memcpy(&af_w, &af_wp_P10.v.f_S59.f_L53, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53 path=preserve-closure:P10/S76/S59/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S59.f_A55[0], 8); memcpy(&af_w, &af_wp_P10.v.f_S59.f_A55[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=preserve-closure:P10/S76/S59/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S59.f_A57[0], 1); memcpy(&af_w, &af_wp_P10.v.f_S59.f_A57[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[0] path=preserve-closure:P10/S76/S59/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S59.f_L58, 4); memcpy(&af_w, &af_wp_P10.v.f_S59.f_L58, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=preserve-closure:P10/S76/S59/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[0].f_L60, 2); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_L60, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60[0] path=preserve-closure:P10/S76/A66[0]/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[0].f_A62[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A62[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0][0] path=preserve-closure:P10/S76/A66[0]/S65/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[0].f_A62[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A62[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0][1] path=preserve-closure:P10/S76/A66[0]/S65/A62[1]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[0].f_A62[2], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A62[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0][2] path=preserve-closure:P10/S76/A66[0]/S65/A62[2]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[0].f_A62[3], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A62[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0][3] path=preserve-closure:P10/S76/A66[0]/S65/A62[3]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[0].f_A64[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[0].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0][0] path=preserve-closure:P10/S76/A66[0]/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[1].f_L60, 2); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_L60, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60[1] path=preserve-closure:P10/S76/A66[1]/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[1].f_A62[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A62[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[1][0] path=preserve-closure:P10/S76/A66[1]/S65/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[1].f_A62[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A62[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[1][1] path=preserve-closure:P10/S76/A66[1]/S65/A62[1]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[1].f_A62[2], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A62[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[1][2] path=preserve-closure:P10/S76/A66[1]/S65/A62[2]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[1].f_A62[3], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A62[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[1][3] path=preserve-closure:P10/S76/A66[1]/S65/A62[3]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[1].f_A64[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A66[1].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1][0] path=preserve-closure:P10/S76/A66[1]/S65/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S75.f_S70.f_A68[0], 1); memcpy(&af_w, &af_wp_P10.v.f_S75.f_S70.f_A68[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67[0] path=preserve-closure:P10/S76/S75/S70/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S75.f_S70.f_A68[1], 1); memcpy(&af_w, &af_wp_P10.v.f_S75.f_S70.f_A68[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67[1] path=preserve-closure:P10/S76/S75/S70/A68[1]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S75.f_S70.f_A68[2], 1); memcpy(&af_w, &af_wp_P10.v.f_S75.f_S70.f_A68[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67[2] path=preserve-closure:P10/S76/S75/S70/A68[2]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S75.f_S70.f_L69, 2); memcpy(&af_w, &af_wp_P10.v.f_S75.f_S70.f_L69, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=preserve-closure:P10/S76/S75/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S75.f_L71, 8); memcpy(&af_w, &af_wp_P10.v.f_S75.f_L71, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71 path=preserve-closure:P10/S76/S75/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S75.f_L72, 8); memcpy(&af_w, &af_wp_P10.v.f_S75.f_L72, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L72 path=preserve-closure:P10/S76/S75/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S75.f_A74[0], 2); memcpy(&af_w, &af_wp_P10.v.f_S75.f_A74[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[0] path=preserve-closure:P10/S76/S75/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A78[0], 8); memcpy(&af_w, &af_exp.f_A78[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L77[0] path=RET/S87/A78[0]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A78[1], 8); memcpy(&af_w, &af_exp.f_A78[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L77[1] path=RET/S87/A78[1]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A78[2], 8); memcpy(&af_w, &af_exp.f_A78[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L77[2] path=RET/S87/A78[2]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A80[0], 8); memcpy(&af_w, &af_exp.f_A80[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L79[0] path=RET/S87/A80[0]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A80[1], 8); memcpy(&af_w, &af_exp.f_A80[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L79[1] path=RET/S87/A80[1]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L81, 8); memcpy(&af_w, &af_exp.f_L81, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L81 path=RET/S87/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L82, 8); memcpy(&af_w, &af_exp.f_L82, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L82 path=RET/S87/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A84[0], 4); memcpy(&af_w, &af_exp.f_A84[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L83[0] path=RET/S87/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A84[1], 4); memcpy(&af_w, &af_exp.f_A84[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L83[1] path=RET/S87/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A84[2], 4); memcpy(&af_w, &af_exp.f_A84[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L83[2] path=RET/S87/A84[2]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A84[3], 4); memcpy(&af_w, &af_exp.f_A84[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L83[3] path=RET/S87/A84[3]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A86[0], 4); memcpy(&af_w, &af_exp.f_A86[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L85[0] path=RET/S87/A86[0]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A86[1], 4); memcpy(&af_w, &af_exp.f_A86[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L85[1] path=RET/S87/A86[1]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A78[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A78[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L77[0] path=cross:RET/S87/A78[0]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A78[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A78[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L77[1] path=cross:RET/S87/A78[1]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A78[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A78[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L77[2] path=cross:RET/S87/A78[2]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A80[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A80[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L79[0] path=cross:RET/S87/A80[0]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A80[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A80[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L79[1] path=cross:RET/S87/A80[1]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L81, 8); memcpy(&af_w, &af_rc_cl.v.f_L81, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L81 path=cross:RET/S87/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L82, 8); memcpy(&af_w, &af_rc_cl.v.f_L82, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L82 path=cross:RET/S87/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A84[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L83[0] path=cross:RET/S87/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A84[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L83[1] path=cross:RET/S87/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A84[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L83[2] path=cross:RET/S87/A84[2]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A84[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L83[3] path=cross:RET/S87/A84[3]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A86[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A86[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L85[0] path=cross:RET/S87/A86[0]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A86[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A86[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L85[1] path=cross:RET/S87/A86[1]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
