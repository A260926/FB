/* AUTO-GENERATED two-direction oracle worker for case r2026-019. */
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

static ffi_type *af_ffi_S13_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S13 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S13_el };

static ffi_type *af_ffi_S16_el[] = {
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &af_ffi_S13,
    &ffi_type_sint8,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S16 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S16_el };

static ffi_type *af_ffi_S18_el[] = {
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S18 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S18_el };

static ffi_type *af_ffi_S22_el[] = {
    &af_ffi_S18,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S22 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S22_el };

static ffi_type *af_ffi_S23_el[] = {
    &ffi_type_sint32,
    &af_ffi_S16,
    &af_ffi_S22,
    NULL
};
static ffi_type af_ffi_S23 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S23_el };

static ffi_type *af_ffi_S35_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S35 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S35_el };

static ffi_type *af_ffi_S37_el[] = {
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_double,
    &af_ffi_S35,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S37 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S37_el };

static ffi_type *af_ffi_S38_el[] = {
    &ffi_type_sint8,
    &af_ffi_S37,
    NULL
};
static ffi_type af_ffi_S38 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S38_el };

static ffi_type *af_ffi_S41_el[] = {
    &ffi_type_sint8,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S41 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S41_el };

static ffi_type *af_ffi_S47_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S47 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S47_el };

static ffi_type *af_ffi_S57_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S57 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S57_el };

static ffi_type *af_ffi_S58_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &af_ffi_S57,
    NULL
};
static ffi_type af_ffi_S58 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S58_el };

static ffi_type *af_ffi_S68_el[] = {
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S68 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S68_el };

static ffi_type *af_ffi_S71_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S71 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S71_el };

static ffi_type *af_ffi_S78_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S78 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S78_el };

static ffi_type *af_ffi_S80_el[] = {
    &af_ffi_S78,
    &af_ffi_S78,
    NULL
};
static ffi_type af_ffi_S80 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S80_el };

static ffi_type *af_ffi_S91_el[] = {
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
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S91 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S91_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S23, af_off);
        printf("FL S23 %zu %u\n", (size_t)af_ffi_S23.size, (unsigned)af_ffi_S23.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S23.elements[af_i] != NULL) {
                printf("FO S23 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S23 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S13, af_off);
        printf("FL S13 %zu %u\n", (size_t)af_ffi_S13.size, (unsigned)af_ffi_S13.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S13.elements[af_i] != NULL) {
                printf("FO S13 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S13 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S37, af_off);
        printf("FL S37 %zu %u\n", (size_t)af_ffi_S37.size, (unsigned)af_ffi_S37.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S37.elements[af_i] != NULL) {
                printf("FO S37 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S37 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S35, af_off);
        printf("FL S35 %zu %u\n", (size_t)af_ffi_S35.size, (unsigned)af_ffi_S35.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S35.elements[af_i] != NULL) {
                printf("FO S35 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S35 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S47, af_off);
        printf("FL S47 %zu %u\n", (size_t)af_ffi_S47.size, (unsigned)af_ffi_S47.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S47.elements[af_i] != NULL) {
                printf("FO S47 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S47 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S58, af_off);
        printf("FL S58 %zu %u\n", (size_t)af_ffi_S58.size, (unsigned)af_ffi_S58.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S58.elements[af_i] != NULL) {
                printf("FO S58 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S58 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S57, af_off);
        printf("FL S57 %zu %u\n", (size_t)af_ffi_S57.size, (unsigned)af_ffi_S57.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S57.elements[af_i] != NULL) {
                printf("FO S57 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S57 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S68, af_off);
        printf("FL S68 %zu %u\n", (size_t)af_ffi_S68.size, (unsigned)af_ffi_S68.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S68.elements[af_i] != NULL) {
                printf("FO S68 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S68 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S80, af_off);
        printf("FL S80 %zu %u\n", (size_t)af_ffi_S80.size, (unsigned)af_ffi_S80.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S80.elements[af_i] != NULL) {
                printf("FO S80 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S80 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S78, af_off);
        printf("FL S78 %zu %u\n", (size_t)af_ffi_S78.size, (unsigned)af_ffi_S78.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S78.elements[af_i] != NULL) {
                printf("FO S78 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S78 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S91, af_off);
        printf("FL S91 %zu %u\n", (size_t)af_ffi_S91.size, (unsigned)af_ffi_S91.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S91.elements[af_i] != NULL) {
                printf("FO S91 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S91 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    af_R_t af_r;
    af_r.f_A82[0] = (uint64_t)((p_P1.f_L24) + (2));
    af_r.f_A82[1] = (uint64_t)((p_P2.f_L39) + (p_P8.f_L67));
    af_r.f_A82[2] = (uint64_t)((p_P1.f_S37.f_S35.f_A30[1]) + (p_P5.f_S57.f_L52));
    af_r.f_A84[0] = (double)((p_P8.f_A66[2]) + (p_P1.f_S37.f_S35.f_A32[1]));
    af_r.f_A84[1] = (double)((p_P10.f_A79[1].f_L75) + (2));
    af_r.f_L85 = (uint64_t)((p_P1.f_S37.f_S35.f_L28) + (p_P0.f_S16.f_S13.f_L7));
    af_r.f_L86 = (double)((p_P8.f_A64[3]) + (2));
    af_r.f_A88[0] = (float)((p_P5.f_S57.f_A56[0]) + (2));
    af_r.f_A88[1] = (float)(p_P1.f_S37.f_S35.f_A30[2]);
    af_r.f_A88[2] = (float)((p_P3.f_L45) + (p_P8.f_L61));
    af_r.f_A90[0] = (int32_t)((p_P0.f_S16.f_L14) + (p_P8.f_A66[1]));
    af_r.f_A90[1] = (int32_t)((p_P1.f_S37.f_L26) + (3));
    af_r.f_A90[2] = (int32_t)(p_P8.f_L61);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A1[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S16.f_L2, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S16.f_A4[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S16.f_A4[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S16.f_S13.f_A6[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_S16.f_S13.f_A6[1], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_S16.f_S13.f_A6[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S16.f_S13.f_A6[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S16.f_S13.f_L7, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S16.f_S13.f_A9[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S16.f_S13.f_A9[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S16.f_S13.f_A9[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S16.f_S13.f_A9[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S16.f_S13.f_L10, &af_b, 4); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S16.f_S13.f_A12[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S16.f_S13.f_A12[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S16.f_L14, &af_b, 1); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_S16.f_L15, &af_b, 4); }
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst).f_S22.f_S18.f_L17, &af_b, 8); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_S22.f_A20[0], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_S22.f_A20[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S22.f_A20[2], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_S22.f_A20[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S22.f_L21, &af_b, 4); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_L24, &af_b, 1); }
    { uint64_t af_b = 0xbfe0000000000000ULL; memcpy(&(*dst).f_S37.f_L25, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S37.f_L26, &af_b, 8); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_S37.f_L27, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S37.f_S35.f_L28, &af_b, 8); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S37.f_S35.f_A30[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S37.f_S35.f_A30[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_S37.f_S35.f_A30[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S37.f_S35.f_A30[3], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S37.f_S35.f_A32[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_S37.f_S35.f_A32[1], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_S37.f_S35.f_A32[2], &af_b, 8); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_S37.f_S35.f_L33, &af_b, 8); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_S37.f_S35.f_L34, &af_b, 4); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_S37.f_L36, &af_b, 4); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L39, &af_b, 1); }
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_L40, &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A43[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A43[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A43[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A43[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L44, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_L45, &af_b, 2); }
    { uint64_t af_b = 0x401f000000000000ULL; memcpy(&(*dst).f_L46, &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000042c80000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_L49, &af_b, 8); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_L50, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S57.f_L51, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_S57.f_L52, &af_b, 1); }
    { uint64_t af_b = 0x401f000000000000ULL; memcpy(&(*dst).f_S57.f_A54[0], &af_b, 8); }
    { uint64_t af_b = 0xc000000000000000ULL; memcpy(&(*dst).f_S57.f_A54[1], &af_b, 8); }
    { uint64_t af_b = 0x3fd0000000000000ULL; memcpy(&(*dst).f_S57.f_A54[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000040000000ULL; memcpy(&(*dst).f_S57.f_A56[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_S57.f_A56[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000040000000ULL; memcpy(&(*dst).f_S57.f_A56[2], &af_b, 4); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L61, &af_b, 8); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_L62, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A64[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A64[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A64[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_A64[3], &af_b, 1); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A66[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_A66[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A66[2], &af_b, 8); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_L67, &af_b, 8); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A70[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A70[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A70[2], &af_b, 1); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A79[0].f_L72, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A79[0].f_A74[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A79[0].f_L75, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_A79[0].f_A77[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A79[0].f_A77[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A79[1].f_L72, &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A79[1].f_A74[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_A79[1].f_L75, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A79[1].f_A77[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A79[1].f_A77[1], &af_b, 1); }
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
    printf("AFCASE r2026-019\n");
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
    af_argtypes[0] = &af_ffi_S23;
    af_argtypes[1] = &af_ffi_S38;
    af_argtypes[2] = &af_ffi_S41;
    af_argtypes[3] = &af_ffi_S47;
    af_argtypes[4] = &ffi_type_float;
    af_argtypes[5] = &af_ffi_S58;
    af_argtypes[6] = &ffi_type_sint8;
    af_argtypes[7] = &ffi_type_sint8;
    af_argtypes[8] = &af_ffi_S68;
    af_argtypes[9] = &af_ffi_S71;
    af_argtypes[10] = &af_ffi_S80;
    af_argtypes[11] = NULL;
    ffi_type *af_rtype = &af_ffi_S91;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A82[0], 8); memcpy(&af_w, &af_exp.f_A82[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L81[0] path=RET/S91/A82[0]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A82[1], 8); memcpy(&af_w, &af_exp.f_A82[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L81[1] path=RET/S91/A82[1]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A82[2], 8); memcpy(&af_w, &af_exp.f_A82[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L81[2] path=RET/S91/A82[2]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A84[0], 8); memcpy(&af_w, &af_exp.f_A84[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L83[0] path=RET/S91/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A84[1], 8); memcpy(&af_w, &af_exp.f_A84[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L83[1] path=RET/S91/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L85, 8); memcpy(&af_w, &af_exp.f_L85, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L85 path=RET/S91/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L86, 8); memcpy(&af_w, &af_exp.f_L86, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L86 path=RET/S91/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A88[0], 4); memcpy(&af_w, &af_exp.f_A88[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L87[0] path=RET/S91/A88[0]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A88[1], 4); memcpy(&af_w, &af_exp.f_A88[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L87[1] path=RET/S91/A88[1]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A88[2], 4); memcpy(&af_w, &af_exp.f_A88[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L87[2] path=RET/S91/A88[2]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A90[0], 4); memcpy(&af_w, &af_exp.f_A90[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L89[0] path=RET/S91/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A90[1], 4); memcpy(&af_w, &af_exp.f_A90[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L89[1] path=RET/S91/A90[1]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A90[2], 4); memcpy(&af_w, &af_exp.f_A90[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L89[2] path=RET/S91/A90[2]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A1[0], 4); memcpy(&af_w, &af_wc_P0.v.f_A1[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0[0] path=P0/S23/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L2, 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_L2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P0/S23/S16/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A4[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0] path=P0/S23/S16/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A4[1], 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1] path=P0/S23/S16/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A6[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A6[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P0/S23/S16/S13/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A6[1], 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A6[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=P0/S23/S16/S13/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A6[2], 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A6[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2] path=P0/S23/S16/S13/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A6[3], 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A6[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[3] path=P0/S23/S16/S13/A6[3]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_L7, 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_L7, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P0/S23/S16/S13/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A9[0], 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A9[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0] path=P0/S23/S16/S13/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A9[1], 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A9[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[1] path=P0/S23/S16/S13/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A9[2], 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A9[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[2] path=P0/S23/S16/S13/A9[2]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A9[3], 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A9[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[3] path=P0/S23/S16/S13/A9[3]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_L10, 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_L10, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=P0/S23/S16/S13/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A12[0], 2); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A12[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=P0/S23/S16/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A12[1], 2); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S13.f_A12[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=P0/S23/S16/S13/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L14, 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_L14, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P0/S23/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L15, 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=P0/S23/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_S18.f_L17, 8); memcpy(&af_w, &af_wc_P0.v.f_S22.f_S18.f_L17, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P0/S23/S22/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_A20[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S22.f_A20[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=P0/S23/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_A20[1], 4); memcpy(&af_w, &af_wc_P0.v.f_S22.f_A20[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=P0/S23/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_A20[2], 4); memcpy(&af_w, &af_wc_P0.v.f_S22.f_A20[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2] path=P0/S23/S22/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_A20[3], 4); memcpy(&af_w, &af_wc_P0.v.f_S22.f_A20[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3] path=P0/S23/S22/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_L21, 4); memcpy(&af_w, &af_wc_P0.v.f_S22.f_L21, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P0/S23/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L24, 1); memcpy(&af_w, &af_wc_P1.v.f_L24, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=P1/S38/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_L25, 8); memcpy(&af_w, &af_wc_P1.v.f_S37.f_L25, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P1/S38/S37/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_L26, 8); memcpy(&af_w, &af_wc_P1.v.f_S37.f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P1/S38/S37/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_L27, 8); memcpy(&af_w, &af_wc_P1.v.f_S37.f_L27, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P1/S38/S37/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_L28, 8); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=P1/S38/S37/S35/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A30[0], 2); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_A30[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0] path=P1/S38/S37/S35/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A30[1], 2); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_A30[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1] path=P1/S38/S37/S35/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A30[2], 2); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_A30[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[2] path=P1/S38/S37/S35/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A30[3], 2); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_A30[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[3] path=P1/S38/S37/S35/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A32[0], 8); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_A32[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[0] path=P1/S38/S37/S35/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A32[1], 8); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_A32[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[1] path=P1/S38/S37/S35/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A32[2], 8); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_A32[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[2] path=P1/S38/S37/S35/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_L33, 8); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_L33, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P1/S38/S37/S35/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_L34, 4); memcpy(&af_w, &af_wc_P1.v.f_S37.f_S35.f_L34, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=P1/S38/S37/S35/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_L36, 4); memcpy(&af_w, &af_wc_P1.v.f_S37.f_L36, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36 path=P1/S38/S37/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L39, 1); memcpy(&af_w, &af_wc_P2.v.f_L39, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=P2/S41/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L40, 4); memcpy(&af_w, &af_wc_P2.v.f_L40, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40 path=P2/S41/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A43[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A43[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[0] path=P3/S47/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A43[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A43[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[1] path=P3/S47/A43[1]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A43[2], 4); memcpy(&af_w, &af_wc_P3.v.f_A43[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[2] path=P3/S47/A43[2]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A43[3], 4); memcpy(&af_w, &af_wc_P3.v.f_A43[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[3] path=P3/S47/A43[3]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L44, 4); memcpy(&af_w, &af_wc_P3.v.f_L44, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=P3/S47/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L45, 2); memcpy(&af_w, &af_wc_P3.v.f_L45, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=P3/S47/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L46, 8); memcpy(&af_w, &af_wc_P3.v.f_L46, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46 path=P3/S47/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wc_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=P4/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L49, 8); memcpy(&af_w, &af_wc_P5.v.f_L49, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=P5/S58/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L50, 8); memcpy(&af_w, &af_wc_P5.v.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=P5/S58/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_L51, 1); memcpy(&af_w, &af_wc_P5.v.f_S57.f_L51, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=P5/S58/S57/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_L52, 1); memcpy(&af_w, &af_wc_P5.v.f_S57.f_L52, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=P5/S58/S57/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A54[0], 8); memcpy(&af_w, &af_wc_P5.v.f_S57.f_A54[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[0] path=P5/S58/S57/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A54[1], 8); memcpy(&af_w, &af_wc_P5.v.f_S57.f_A54[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[1] path=P5/S58/S57/A54[1]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A54[2], 8); memcpy(&af_w, &af_wc_P5.v.f_S57.f_A54[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[2] path=P5/S58/S57/A54[2]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A56[0], 4); memcpy(&af_w, &af_wc_P5.v.f_S57.f_A56[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[0] path=P5/S58/S57/A56[0]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A56[1], 4); memcpy(&af_w, &af_wc_P5.v.f_S57.f_A56[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[1] path=P5/S58/S57/A56[1]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A56[2], 4); memcpy(&af_w, &af_wc_P5.v.f_S57.f_A56[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[2] path=P5/S58/S57/A56[2]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 1); memcpy(&af_w, &af_wc_P6.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=P6/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 1); memcpy(&af_w, &af_wc_P7.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=P7/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L61, 8); memcpy(&af_w, &af_wc_P8.v.f_L61, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=P8/S68/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L62, 4); memcpy(&af_w, &af_wc_P8.v.f_L62, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62 path=P8/S68/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A64[0], 1); memcpy(&af_w, &af_wc_P8.v.f_A64[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0] path=P8/S68/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A64[1], 1); memcpy(&af_w, &af_wc_P8.v.f_A64[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1] path=P8/S68/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A64[2], 1); memcpy(&af_w, &af_wc_P8.v.f_A64[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[2] path=P8/S68/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A64[3], 1); memcpy(&af_w, &af_wc_P8.v.f_A64[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[3] path=P8/S68/A64[3]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A66[0], 8); memcpy(&af_w, &af_wc_P8.v.f_A66[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[0] path=P8/S68/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A66[1], 8); memcpy(&af_w, &af_wc_P8.v.f_A66[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[1] path=P8/S68/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A66[2], 8); memcpy(&af_w, &af_wc_P8.v.f_A66[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[2] path=P8/S68/A66[2]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L67, 8); memcpy(&af_w, &af_wc_P8.v.f_L67, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67 path=P8/S68/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A70[0], 1); memcpy(&af_w, &af_wc_P9.v.f_A70[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69[0] path=P9/S71/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A70[1], 1); memcpy(&af_w, &af_wc_P9.v.f_A70[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69[1] path=P9/S71/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A70[2], 1); memcpy(&af_w, &af_wc_P9.v.f_A70[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69[2] path=P9/S71/A70[2]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_L72, 4); memcpy(&af_w, &af_wc_P10.v.f_A79[0].f_L72, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L72[0] path=P10/S80/A79[0]/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_A74[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A79[0].f_A74[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[0][0] path=P10/S80/A79[0]/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_L75, 1); memcpy(&af_w, &af_wc_P10.v.f_A79[0].f_L75, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75[0] path=P10/S80/A79[0]/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_A77[0], 1); memcpy(&af_w, &af_wc_P10.v.f_A79[0].f_A77[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[0][0] path=P10/S80/A79[0]/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_A77[1], 1); memcpy(&af_w, &af_wc_P10.v.f_A79[0].f_A77[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[0][1] path=P10/S80/A79[0]/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_L72, 4); memcpy(&af_w, &af_wc_P10.v.f_A79[1].f_L72, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L72[1] path=P10/S80/A79[1]/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_A74[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A79[1].f_A74[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[1][0] path=P10/S80/A79[1]/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_L75, 1); memcpy(&af_w, &af_wc_P10.v.f_A79[1].f_L75, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75[1] path=P10/S80/A79[1]/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_A77[0], 1); memcpy(&af_w, &af_wc_P10.v.f_A79[1].f_A77[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[1][0] path=P10/S80/A79[1]/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_A77[1], 1); memcpy(&af_w, &af_wc_P10.v.f_A79[1].f_A77[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[1][1] path=P10/S80/A79[1]/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A1[0], 4); memcpy(&af_w, &af_wp_P0.v.f_A1[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0[0] path=preserve:P0/S23/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_L2, 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P0/S23/S16/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_A4[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0] path=preserve:P0/S23/S16/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_A4[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1] path=preserve:P0/S23/S16/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A6[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A6[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P0/S23/S16/S13/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A6[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A6[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=preserve:P0/S23/S16/S13/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A6[2], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A6[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2] path=preserve:P0/S23/S16/S13/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A6[3], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A6[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[3] path=preserve:P0/S23/S16/S13/A6[3]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_L7, 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_L7, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P0/S23/S16/S13/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A9[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A9[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0] path=preserve:P0/S23/S16/S13/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A9[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A9[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[1] path=preserve:P0/S23/S16/S13/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A9[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A9[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[2] path=preserve:P0/S23/S16/S13/A9[2]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A9[3], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A9[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[3] path=preserve:P0/S23/S16/S13/A9[3]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_L10, 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_L10, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=preserve:P0/S23/S16/S13/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A12[0], 2); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A12[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=preserve:P0/S23/S16/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S13.f_A12[1], 2); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A12[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=preserve:P0/S23/S16/S13/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_L14, 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L14, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P0/S23/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_L15, 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=preserve:P0/S23/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S22.f_S18.f_L17, 8); memcpy(&af_w, &af_wp_P0.v.f_S22.f_S18.f_L17, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P0/S23/S22/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S22.f_A20[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_A20[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=preserve:P0/S23/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S22.f_A20[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_A20[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=preserve:P0/S23/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S22.f_A20[2], 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_A20[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2] path=preserve:P0/S23/S22/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S22.f_A20[3], 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_A20[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3] path=preserve:P0/S23/S22/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S22.f_L21, 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_L21, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P0/S23/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L24, 1); memcpy(&af_w, &af_wp_P1.v.f_L24, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=preserve:P1/S38/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_L25, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_L25, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P1/S38/S37/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_L26, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P1/S38/S37/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_L27, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_L27, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P1/S38/S37/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_L28, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=preserve:P1/S38/S37/S35/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_A30[0], 2); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A30[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0] path=preserve:P1/S38/S37/S35/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_A30[1], 2); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A30[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1] path=preserve:P1/S38/S37/S35/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_A30[2], 2); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A30[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[2] path=preserve:P1/S38/S37/S35/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_A30[3], 2); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A30[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[3] path=preserve:P1/S38/S37/S35/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_A32[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A32[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[0] path=preserve:P1/S38/S37/S35/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_A32[1], 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A32[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[1] path=preserve:P1/S38/S37/S35/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_A32[2], 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A32[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[2] path=preserve:P1/S38/S37/S35/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_L33, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_L33, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P1/S38/S37/S35/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_S35.f_L34, 4); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_L34, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=preserve:P1/S38/S37/S35/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S37.f_L36, 4); memcpy(&af_w, &af_wp_P1.v.f_S37.f_L36, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36 path=preserve:P1/S38/S37/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L39, 1); memcpy(&af_w, &af_wp_P2.v.f_L39, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=preserve:P2/S41/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L40, 4); memcpy(&af_w, &af_wp_P2.v.f_L40, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40 path=preserve:P2/S41/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A43[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A43[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[0] path=preserve:P3/S47/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A43[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A43[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[1] path=preserve:P3/S47/A43[1]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A43[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A43[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[2] path=preserve:P3/S47/A43[2]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A43[3], 4); memcpy(&af_w, &af_wp_P3.v.f_A43[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[3] path=preserve:P3/S47/A43[3]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L44, 4); memcpy(&af_w, &af_wp_P3.v.f_L44, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=preserve:P3/S47/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L45, 2); memcpy(&af_w, &af_wp_P3.v.f_L45, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=preserve:P3/S47/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L46, 8); memcpy(&af_w, &af_wp_P3.v.f_L46, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46 path=preserve:P3/S47/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=preserve:P4/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L49, 8); memcpy(&af_w, &af_wp_P5.v.f_L49, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=preserve:P5/S58/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L50, 8); memcpy(&af_w, &af_wp_P5.v.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=preserve:P5/S58/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S57.f_L51, 1); memcpy(&af_w, &af_wp_P5.v.f_S57.f_L51, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=preserve:P5/S58/S57/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S57.f_L52, 1); memcpy(&af_w, &af_wp_P5.v.f_S57.f_L52, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=preserve:P5/S58/S57/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S57.f_A54[0], 8); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A54[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[0] path=preserve:P5/S58/S57/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S57.f_A54[1], 8); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A54[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[1] path=preserve:P5/S58/S57/A54[1]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S57.f_A54[2], 8); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A54[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[2] path=preserve:P5/S58/S57/A54[2]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S57.f_A56[0], 4); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A56[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[0] path=preserve:P5/S58/S57/A56[0]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S57.f_A56[1], 4); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A56[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[1] path=preserve:P5/S58/S57/A56[1]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S57.f_A56[2], 4); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A56[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[2] path=preserve:P5/S58/S57/A56[2]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v, 1); memcpy(&af_w, &af_wp_P6.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=preserve:P6/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 1); memcpy(&af_w, &af_wp_P7.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=preserve:P7/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L61, 8); memcpy(&af_w, &af_wp_P8.v.f_L61, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=preserve:P8/S68/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L62, 4); memcpy(&af_w, &af_wp_P8.v.f_L62, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62 path=preserve:P8/S68/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A64[0], 1); memcpy(&af_w, &af_wp_P8.v.f_A64[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0] path=preserve:P8/S68/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A64[1], 1); memcpy(&af_w, &af_wp_P8.v.f_A64[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1] path=preserve:P8/S68/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A64[2], 1); memcpy(&af_w, &af_wp_P8.v.f_A64[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[2] path=preserve:P8/S68/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A64[3], 1); memcpy(&af_w, &af_wp_P8.v.f_A64[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[3] path=preserve:P8/S68/A64[3]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A66[0], 8); memcpy(&af_w, &af_wp_P8.v.f_A66[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[0] path=preserve:P8/S68/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A66[1], 8); memcpy(&af_w, &af_wp_P8.v.f_A66[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[1] path=preserve:P8/S68/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A66[2], 8); memcpy(&af_w, &af_wp_P8.v.f_A66[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[2] path=preserve:P8/S68/A66[2]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L67, 8); memcpy(&af_w, &af_wp_P8.v.f_L67, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67 path=preserve:P8/S68/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A70[0], 1); memcpy(&af_w, &af_wp_P9.v.f_A70[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69[0] path=preserve:P9/S71/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A70[1], 1); memcpy(&af_w, &af_wp_P9.v.f_A70[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69[1] path=preserve:P9/S71/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A70[2], 1); memcpy(&af_w, &af_wp_P9.v.f_A70[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69[2] path=preserve:P9/S71/A70[2]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[0].f_L72, 4); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_L72, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L72[0] path=preserve:P10/S80/A79[0]/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[0].f_A74[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_A74[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[0][0] path=preserve:P10/S80/A79[0]/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[0].f_L75, 1); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_L75, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75[0] path=preserve:P10/S80/A79[0]/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[0].f_A77[0], 1); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_A77[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[0][0] path=preserve:P10/S80/A79[0]/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[0].f_A77[1], 1); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_A77[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[0][1] path=preserve:P10/S80/A79[0]/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[1].f_L72, 4); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_L72, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L72[1] path=preserve:P10/S80/A79[1]/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[1].f_A74[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_A74[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[1][0] path=preserve:P10/S80/A79[1]/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[1].f_L75, 1); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_L75, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75[1] path=preserve:P10/S80/A79[1]/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[1].f_A77[0], 1); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_A77[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[1][0] path=preserve:P10/S80/A79[1]/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A79[1].f_A77[1], 1); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_A77[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[1][1] path=preserve:P10/S80/A79[1]/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A82[0], 8); memcpy(&af_w, &af_exp.f_A82[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L81[0] path=RET/S91/A82[0]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A82[1], 8); memcpy(&af_w, &af_exp.f_A82[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L81[1] path=RET/S91/A82[1]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A82[2], 8); memcpy(&af_w, &af_exp.f_A82[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L81[2] path=RET/S91/A82[2]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[0], 8); memcpy(&af_w, &af_exp.f_A84[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L83[0] path=RET/S91/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[1], 8); memcpy(&af_w, &af_exp.f_A84[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L83[1] path=RET/S91/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L85, 8); memcpy(&af_w, &af_exp.f_L85, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L85 path=RET/S91/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L86, 8); memcpy(&af_w, &af_exp.f_L86, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L86 path=RET/S91/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A88[0], 4); memcpy(&af_w, &af_exp.f_A88[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L87[0] path=RET/S91/A88[0]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A88[1], 4); memcpy(&af_w, &af_exp.f_A88[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L87[1] path=RET/S91/A88[1]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A88[2], 4); memcpy(&af_w, &af_exp.f_A88[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L87[2] path=RET/S91/A88[2]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[0], 4); memcpy(&af_w, &af_exp.f_A90[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L89[0] path=RET/S91/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[1], 4); memcpy(&af_w, &af_exp.f_A90[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L89[1] path=RET/S91/A90[1]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[2], 4); memcpy(&af_w, &af_exp.f_A90[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L89[2] path=RET/S91/A90[2]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A1[0], 4); memcpy(&af_w, &af_wl_P0.v.f_A1[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0[0] path=P0/S23/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L2, 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_L2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P0/S23/S16/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A4[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0] path=P0/S23/S16/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A4[1], 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1] path=P0/S23/S16/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A6[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A6[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P0/S23/S16/S13/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A6[1], 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A6[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=P0/S23/S16/S13/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A6[2], 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A6[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2] path=P0/S23/S16/S13/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A6[3], 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A6[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[3] path=P0/S23/S16/S13/A6[3]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_L7, 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_L7, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P0/S23/S16/S13/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A9[0], 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A9[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0] path=P0/S23/S16/S13/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A9[1], 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A9[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[1] path=P0/S23/S16/S13/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A9[2], 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A9[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[2] path=P0/S23/S16/S13/A9[2]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A9[3], 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A9[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[3] path=P0/S23/S16/S13/A9[3]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_L10, 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_L10, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=P0/S23/S16/S13/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A12[0], 2); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A12[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=P0/S23/S16/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S13.f_A12[1], 2); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S13.f_A12[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=P0/S23/S16/S13/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L14, 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_L14, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P0/S23/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L15, 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=P0/S23/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_S18.f_L17, 8); memcpy(&af_w, &af_wl_P0.v.f_S22.f_S18.f_L17, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P0/S23/S22/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_A20[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S22.f_A20[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=P0/S23/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_A20[1], 4); memcpy(&af_w, &af_wl_P0.v.f_S22.f_A20[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=P0/S23/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_A20[2], 4); memcpy(&af_w, &af_wl_P0.v.f_S22.f_A20[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2] path=P0/S23/S22/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_A20[3], 4); memcpy(&af_w, &af_wl_P0.v.f_S22.f_A20[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3] path=P0/S23/S22/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S22.f_L21, 4); memcpy(&af_w, &af_wl_P0.v.f_S22.f_L21, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P0/S23/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L24, 1); memcpy(&af_w, &af_wl_P1.v.f_L24, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=P1/S38/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_L25, 8); memcpy(&af_w, &af_wl_P1.v.f_S37.f_L25, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P1/S38/S37/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_L26, 8); memcpy(&af_w, &af_wl_P1.v.f_S37.f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P1/S38/S37/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_L27, 8); memcpy(&af_w, &af_wl_P1.v.f_S37.f_L27, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P1/S38/S37/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_L28, 8); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=P1/S38/S37/S35/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A30[0], 2); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_A30[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0] path=P1/S38/S37/S35/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A30[1], 2); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_A30[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1] path=P1/S38/S37/S35/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A30[2], 2); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_A30[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[2] path=P1/S38/S37/S35/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A30[3], 2); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_A30[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[3] path=P1/S38/S37/S35/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A32[0], 8); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_A32[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[0] path=P1/S38/S37/S35/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A32[1], 8); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_A32[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[1] path=P1/S38/S37/S35/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_A32[2], 8); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_A32[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[2] path=P1/S38/S37/S35/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_L33, 8); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_L33, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P1/S38/S37/S35/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_S35.f_L34, 4); memcpy(&af_w, &af_wl_P1.v.f_S37.f_S35.f_L34, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=P1/S38/S37/S35/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S37.f_L36, 4); memcpy(&af_w, &af_wl_P1.v.f_S37.f_L36, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36 path=P1/S38/S37/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L39, 1); memcpy(&af_w, &af_wl_P2.v.f_L39, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=P2/S41/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L40, 4); memcpy(&af_w, &af_wl_P2.v.f_L40, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40 path=P2/S41/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A43[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A43[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[0] path=P3/S47/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A43[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A43[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[1] path=P3/S47/A43[1]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A43[2], 4); memcpy(&af_w, &af_wl_P3.v.f_A43[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[2] path=P3/S47/A43[2]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A43[3], 4); memcpy(&af_w, &af_wl_P3.v.f_A43[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[3] path=P3/S47/A43[3]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L44, 4); memcpy(&af_w, &af_wl_P3.v.f_L44, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=P3/S47/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L45, 2); memcpy(&af_w, &af_wl_P3.v.f_L45, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=P3/S47/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L46, 8); memcpy(&af_w, &af_wl_P3.v.f_L46, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46 path=P3/S47/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wl_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=P4/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L49, 8); memcpy(&af_w, &af_wl_P5.v.f_L49, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=P5/S58/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L50, 8); memcpy(&af_w, &af_wl_P5.v.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=P5/S58/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_L51, 1); memcpy(&af_w, &af_wl_P5.v.f_S57.f_L51, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=P5/S58/S57/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_L52, 1); memcpy(&af_w, &af_wl_P5.v.f_S57.f_L52, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=P5/S58/S57/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A54[0], 8); memcpy(&af_w, &af_wl_P5.v.f_S57.f_A54[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[0] path=P5/S58/S57/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A54[1], 8); memcpy(&af_w, &af_wl_P5.v.f_S57.f_A54[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[1] path=P5/S58/S57/A54[1]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A54[2], 8); memcpy(&af_w, &af_wl_P5.v.f_S57.f_A54[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[2] path=P5/S58/S57/A54[2]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A56[0], 4); memcpy(&af_w, &af_wl_P5.v.f_S57.f_A56[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[0] path=P5/S58/S57/A56[0]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A56[1], 4); memcpy(&af_w, &af_wl_P5.v.f_S57.f_A56[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[1] path=P5/S58/S57/A56[1]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S57.f_A56[2], 4); memcpy(&af_w, &af_wl_P5.v.f_S57.f_A56[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[2] path=P5/S58/S57/A56[2]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 1); memcpy(&af_w, &af_wl_P6.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=P6/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 1); memcpy(&af_w, &af_wl_P7.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=P7/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L61, 8); memcpy(&af_w, &af_wl_P8.v.f_L61, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=P8/S68/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L62, 4); memcpy(&af_w, &af_wl_P8.v.f_L62, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62 path=P8/S68/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A64[0], 1); memcpy(&af_w, &af_wl_P8.v.f_A64[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0] path=P8/S68/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A64[1], 1); memcpy(&af_w, &af_wl_P8.v.f_A64[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1] path=P8/S68/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A64[2], 1); memcpy(&af_w, &af_wl_P8.v.f_A64[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[2] path=P8/S68/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A64[3], 1); memcpy(&af_w, &af_wl_P8.v.f_A64[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[3] path=P8/S68/A64[3]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A66[0], 8); memcpy(&af_w, &af_wl_P8.v.f_A66[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[0] path=P8/S68/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A66[1], 8); memcpy(&af_w, &af_wl_P8.v.f_A66[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[1] path=P8/S68/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A66[2], 8); memcpy(&af_w, &af_wl_P8.v.f_A66[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[2] path=P8/S68/A66[2]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L67, 8); memcpy(&af_w, &af_wl_P8.v.f_L67, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67 path=P8/S68/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A70[0], 1); memcpy(&af_w, &af_wl_P9.v.f_A70[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69[0] path=P9/S71/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A70[1], 1); memcpy(&af_w, &af_wl_P9.v.f_A70[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69[1] path=P9/S71/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A70[2], 1); memcpy(&af_w, &af_wl_P9.v.f_A70[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69[2] path=P9/S71/A70[2]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_L72, 4); memcpy(&af_w, &af_wl_P10.v.f_A79[0].f_L72, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L72[0] path=P10/S80/A79[0]/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_A74[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A79[0].f_A74[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[0][0] path=P10/S80/A79[0]/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_L75, 1); memcpy(&af_w, &af_wl_P10.v.f_A79[0].f_L75, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75[0] path=P10/S80/A79[0]/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_A77[0], 1); memcpy(&af_w, &af_wl_P10.v.f_A79[0].f_A77[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[0][0] path=P10/S80/A79[0]/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[0].f_A77[1], 1); memcpy(&af_w, &af_wl_P10.v.f_A79[0].f_A77[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[0][1] path=P10/S80/A79[0]/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_L72, 4); memcpy(&af_w, &af_wl_P10.v.f_A79[1].f_L72, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L72[1] path=P10/S80/A79[1]/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_A74[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A79[1].f_A74[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[1][0] path=P10/S80/A79[1]/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_L75, 1); memcpy(&af_w, &af_wl_P10.v.f_A79[1].f_L75, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75[1] path=P10/S80/A79[1]/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_A77[0], 1); memcpy(&af_w, &af_wl_P10.v.f_A79[1].f_A77[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[1][0] path=P10/S80/A79[1]/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A79[1].f_A77[1], 1); memcpy(&af_w, &af_wl_P10.v.f_A79[1].f_A77[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[1][1] path=P10/S80/A79[1]/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A1[0], 4); memcpy(&af_w, &af_wp_P0.v.f_A1[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0[0] path=preserve-closure:P0/S23/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_L2, 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P0/S23/S16/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_A4[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0] path=preserve-closure:P0/S23/S16/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_A4[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1] path=preserve-closure:P0/S23/S16/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A6[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A6[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P0/S23/S16/S13/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A6[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A6[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=preserve-closure:P0/S23/S16/S13/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A6[2], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A6[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2] path=preserve-closure:P0/S23/S16/S13/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A6[3], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A6[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[3] path=preserve-closure:P0/S23/S16/S13/A6[3]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_L7, 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_L7, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P0/S23/S16/S13/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A9[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A9[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0] path=preserve-closure:P0/S23/S16/S13/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A9[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A9[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[1] path=preserve-closure:P0/S23/S16/S13/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A9[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A9[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[2] path=preserve-closure:P0/S23/S16/S13/A9[2]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A9[3], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A9[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[3] path=preserve-closure:P0/S23/S16/S13/A9[3]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_L10, 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_L10, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=preserve-closure:P0/S23/S16/S13/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A12[0], 2); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A12[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=preserve-closure:P0/S23/S16/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S13.f_A12[1], 2); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S13.f_A12[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=preserve-closure:P0/S23/S16/S13/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_L14, 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L14, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P0/S23/S16/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_L15, 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=preserve-closure:P0/S23/S16/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S22.f_S18.f_L17, 8); memcpy(&af_w, &af_wp_P0.v.f_S22.f_S18.f_L17, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P0/S23/S22/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S22.f_A20[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_A20[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=preserve-closure:P0/S23/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S22.f_A20[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_A20[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=preserve-closure:P0/S23/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S22.f_A20[2], 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_A20[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2] path=preserve-closure:P0/S23/S22/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S22.f_A20[3], 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_A20[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3] path=preserve-closure:P0/S23/S22/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S22.f_L21, 4); memcpy(&af_w, &af_wp_P0.v.f_S22.f_L21, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P0/S23/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L24, 1); memcpy(&af_w, &af_wp_P1.v.f_L24, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=preserve-closure:P1/S38/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_L25, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_L25, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P1/S38/S37/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_L26, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P1/S38/S37/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_L27, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_L27, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P1/S38/S37/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_L28, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=preserve-closure:P1/S38/S37/S35/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_A30[0], 2); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A30[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0] path=preserve-closure:P1/S38/S37/S35/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_A30[1], 2); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A30[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1] path=preserve-closure:P1/S38/S37/S35/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_A30[2], 2); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A30[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[2] path=preserve-closure:P1/S38/S37/S35/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_A30[3], 2); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A30[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[3] path=preserve-closure:P1/S38/S37/S35/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_A32[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A32[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[0] path=preserve-closure:P1/S38/S37/S35/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_A32[1], 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A32[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[1] path=preserve-closure:P1/S38/S37/S35/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_A32[2], 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_A32[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[2] path=preserve-closure:P1/S38/S37/S35/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_L33, 8); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_L33, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P1/S38/S37/S35/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_S35.f_L34, 4); memcpy(&af_w, &af_wp_P1.v.f_S37.f_S35.f_L34, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=preserve-closure:P1/S38/S37/S35/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S37.f_L36, 4); memcpy(&af_w, &af_wp_P1.v.f_S37.f_L36, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36 path=preserve-closure:P1/S38/S37/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L39, 1); memcpy(&af_w, &af_wp_P2.v.f_L39, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=preserve-closure:P2/S41/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L40, 4); memcpy(&af_w, &af_wp_P2.v.f_L40, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40 path=preserve-closure:P2/S41/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A43[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A43[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[0] path=preserve-closure:P3/S47/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A43[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A43[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[1] path=preserve-closure:P3/S47/A43[1]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A43[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A43[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[2] path=preserve-closure:P3/S47/A43[2]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A43[3], 4); memcpy(&af_w, &af_wp_P3.v.f_A43[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[3] path=preserve-closure:P3/S47/A43[3]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L44, 4); memcpy(&af_w, &af_wp_P3.v.f_L44, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=preserve-closure:P3/S47/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L45, 2); memcpy(&af_w, &af_wp_P3.v.f_L45, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=preserve-closure:P3/S47/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L46, 8); memcpy(&af_w, &af_wp_P3.v.f_L46, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46 path=preserve-closure:P3/S47/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=preserve-closure:P4/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L49, 8); memcpy(&af_w, &af_wp_P5.v.f_L49, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=preserve-closure:P5/S58/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L50, 8); memcpy(&af_w, &af_wp_P5.v.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=preserve-closure:P5/S58/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S57.f_L51, 1); memcpy(&af_w, &af_wp_P5.v.f_S57.f_L51, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=preserve-closure:P5/S58/S57/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S57.f_L52, 1); memcpy(&af_w, &af_wp_P5.v.f_S57.f_L52, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=preserve-closure:P5/S58/S57/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S57.f_A54[0], 8); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A54[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[0] path=preserve-closure:P5/S58/S57/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S57.f_A54[1], 8); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A54[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[1] path=preserve-closure:P5/S58/S57/A54[1]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S57.f_A54[2], 8); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A54[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[2] path=preserve-closure:P5/S58/S57/A54[2]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S57.f_A56[0], 4); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A56[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[0] path=preserve-closure:P5/S58/S57/A56[0]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S57.f_A56[1], 4); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A56[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[1] path=preserve-closure:P5/S58/S57/A56[1]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S57.f_A56[2], 4); memcpy(&af_w, &af_wp_P5.v.f_S57.f_A56[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[2] path=preserve-closure:P5/S58/S57/A56[2]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v, 1); memcpy(&af_w, &af_wp_P6.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=preserve-closure:P6/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 1); memcpy(&af_w, &af_wp_P7.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=preserve-closure:P7/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L61, 8); memcpy(&af_w, &af_wp_P8.v.f_L61, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=preserve-closure:P8/S68/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L62, 4); memcpy(&af_w, &af_wp_P8.v.f_L62, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62 path=preserve-closure:P8/S68/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A64[0], 1); memcpy(&af_w, &af_wp_P8.v.f_A64[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0] path=preserve-closure:P8/S68/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A64[1], 1); memcpy(&af_w, &af_wp_P8.v.f_A64[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1] path=preserve-closure:P8/S68/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A64[2], 1); memcpy(&af_w, &af_wp_P8.v.f_A64[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[2] path=preserve-closure:P8/S68/A64[2]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A64[3], 1); memcpy(&af_w, &af_wp_P8.v.f_A64[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[3] path=preserve-closure:P8/S68/A64[3]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A66[0], 8); memcpy(&af_w, &af_wp_P8.v.f_A66[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[0] path=preserve-closure:P8/S68/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A66[1], 8); memcpy(&af_w, &af_wp_P8.v.f_A66[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[1] path=preserve-closure:P8/S68/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A66[2], 8); memcpy(&af_w, &af_wp_P8.v.f_A66[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[2] path=preserve-closure:P8/S68/A66[2]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L67, 8); memcpy(&af_w, &af_wp_P8.v.f_L67, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67 path=preserve-closure:P8/S68/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A70[0], 1); memcpy(&af_w, &af_wp_P9.v.f_A70[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69[0] path=preserve-closure:P9/S71/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A70[1], 1); memcpy(&af_w, &af_wp_P9.v.f_A70[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69[1] path=preserve-closure:P9/S71/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A70[2], 1); memcpy(&af_w, &af_wp_P9.v.f_A70[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69[2] path=preserve-closure:P9/S71/A70[2]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[0].f_L72, 4); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_L72, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L72[0] path=preserve-closure:P10/S80/A79[0]/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[0].f_A74[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_A74[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[0][0] path=preserve-closure:P10/S80/A79[0]/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[0].f_L75, 1); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_L75, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75[0] path=preserve-closure:P10/S80/A79[0]/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[0].f_A77[0], 1); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_A77[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[0][0] path=preserve-closure:P10/S80/A79[0]/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[0].f_A77[1], 1); memcpy(&af_w, &af_wp_P10.v.f_A79[0].f_A77[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[0][1] path=preserve-closure:P10/S80/A79[0]/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[1].f_L72, 4); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_L72, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L72[1] path=preserve-closure:P10/S80/A79[1]/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[1].f_A74[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_A74[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[1][0] path=preserve-closure:P10/S80/A79[1]/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[1].f_L75, 1); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_L75, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75[1] path=preserve-closure:P10/S80/A79[1]/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[1].f_A77[0], 1); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_A77[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[1][0] path=preserve-closure:P10/S80/A79[1]/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A79[1].f_A77[1], 1); memcpy(&af_w, &af_wp_P10.v.f_A79[1].f_A77[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[1][1] path=preserve-closure:P10/S80/A79[1]/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A82[0], 8); memcpy(&af_w, &af_exp.f_A82[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L81[0] path=RET/S91/A82[0]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A82[1], 8); memcpy(&af_w, &af_exp.f_A82[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L81[1] path=RET/S91/A82[1]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A82[2], 8); memcpy(&af_w, &af_exp.f_A82[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L81[2] path=RET/S91/A82[2]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A84[0], 8); memcpy(&af_w, &af_exp.f_A84[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L83[0] path=RET/S91/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A84[1], 8); memcpy(&af_w, &af_exp.f_A84[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L83[1] path=RET/S91/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L85, 8); memcpy(&af_w, &af_exp.f_L85, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L85 path=RET/S91/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L86, 8); memcpy(&af_w, &af_exp.f_L86, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L86 path=RET/S91/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A88[0], 4); memcpy(&af_w, &af_exp.f_A88[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L87[0] path=RET/S91/A88[0]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A88[1], 4); memcpy(&af_w, &af_exp.f_A88[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L87[1] path=RET/S91/A88[1]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A88[2], 4); memcpy(&af_w, &af_exp.f_A88[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L87[2] path=RET/S91/A88[2]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A90[0], 4); memcpy(&af_w, &af_exp.f_A90[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L89[0] path=RET/S91/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A90[1], 4); memcpy(&af_w, &af_exp.f_A90[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L89[1] path=RET/S91/A90[1]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A90[2], 4); memcpy(&af_w, &af_exp.f_A90[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L89[2] path=RET/S91/A90[2]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A82[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A82[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L81[0] path=cross:RET/S91/A82[0]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A82[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A82[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L81[1] path=cross:RET/S91/A82[1]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A82[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A82[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L81[2] path=cross:RET/S91/A82[2]/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A84[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L83[0] path=cross:RET/S91/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A84[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A84[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L83[1] path=cross:RET/S91/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L85, 8); memcpy(&af_w, &af_rc_cl.v.f_L85, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L85 path=cross:RET/S91/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L86, 8); memcpy(&af_w, &af_rc_cl.v.f_L86, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L86 path=cross:RET/S91/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A88[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A88[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L87[0] path=cross:RET/S91/A88[0]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A88[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A88[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L87[1] path=cross:RET/S91/A88[1]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A88[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A88[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L87[2] path=cross:RET/S91/A88[2]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A90[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L89[0] path=cross:RET/S91/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A90[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L89[1] path=cross:RET/S91/A90[1]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A90[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L89[2] path=cross:RET/S91/A90[2]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
