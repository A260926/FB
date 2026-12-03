/* AUTO-GENERATED two-direction oracle worker for case r12345-022. */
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

static ffi_type *af_ffi_S4_el[] = {
    &ffi_type_float,
    &ffi_type_uint64,
    &ffi_type_sint32,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S4 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S4_el };

static ffi_type *af_ffi_S8_el[] = {
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S8 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S8_el };

static ffi_type *af_ffi_S10_el[] = {
    &ffi_type_double,
    &ffi_type_float,
    &af_ffi_S8,
    NULL
};
static ffi_type af_ffi_S10 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S10_el };

static ffi_type *af_ffi_S19_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_float,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S19 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S19_el };

static ffi_type *af_ffi_S21_el[] = {
    &af_ffi_S19,
    NULL
};
static ffi_type af_ffi_S21 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S21_el };

static ffi_type *af_ffi_S25_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S25 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S25_el };

static ffi_type *af_ffi_S28_el[] = {
    &ffi_type_uint16,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S28 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S28_el };

static ffi_type *af_ffi_S30_el[] = {
    &af_ffi_S28,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S30 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S30_el };

static ffi_type *af_ffi_S34_el[] = {
    &af_ffi_S30,
    &ffi_type_float,
    &ffi_type_uint64,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S34 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S34_el };

static ffi_type *af_ffi_S42_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S42 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S42_el };

static ffi_type *af_ffi_S43_el[] = {
    &af_ffi_S42,
    NULL
};
static ffi_type af_ffi_S43 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S43_el };

static ffi_type *af_ffi_S44_el[] = {
    &ffi_type_uint64,
    &af_ffi_S43,
    NULL
};
static ffi_type af_ffi_S44 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S44_el };

static ffi_type *af_ffi_S49_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S49 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S49_el };

static ffi_type *af_ffi_S57_el[] = {
    &af_ffi_S49,
    &af_ffi_S49,
    &ffi_type_uint64,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S57 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S57_el };

static ffi_type *af_ffi_S62_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S62 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S62_el };

static ffi_type *af_ffi_S67_el[] = {
    &af_ffi_S62,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S67 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S67_el };

static ffi_type *af_ffi_S78_el[] = {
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
static ffi_type af_ffi_S78 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S78_el };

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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S28, af_off);
        printf("FL S28 %zu %u\n", (size_t)af_ffi_S28.size, (unsigned)af_ffi_S28.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S28.elements[af_i] != NULL) {
                printf("FO S28 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S28 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S43, af_off);
        printf("FL S43 %zu %u\n", (size_t)af_ffi_S43.size, (unsigned)af_ffi_S43.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S43.elements[af_i] != NULL) {
                printf("FO S43 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S43 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S42, af_off);
        printf("FL S42 %zu %u\n", (size_t)af_ffi_S42.size, (unsigned)af_ffi_S42.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S42.elements[af_i] != NULL) {
                printf("FO S42 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S42 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    af_R_t af_r;
    af_r.f_A69[0] = (uint64_t)(p_P6.f_S43.f_S42.f_A41[0]);
    af_r.f_A69[1] = (uint64_t)((p_P4.f_L22) + (3));
    af_r.f_A69[2] = (uint64_t)(p_P8.f_A50[0].f_L48);
    af_r.f_A71[0] = (double)(p_P0.f_L2);
    af_r.f_A71[1] = (double)(p_P10.f_S62.f_A60[2]);
    af_r.f_L72 = (uint64_t)(p_P5.f_L31);
    af_r.f_L73 = (double)((p_P3.f_A20[0].f_A13[0]) + (p_P5.f_L31));
    af_r.f_A75[0] = (float)((p_P8.f_A53[1]) + (p_P8.f_A55[1]));
    af_r.f_A75[1] = (float)((p_P4.f_A24[1]) + (p_P8.f_A53[1]));
    af_r.f_A75[2] = (float)((p_P6.f_S43.f_S42.f_A37[2]) + (1));
    af_r.f_A75[3] = (float)(p_P10.f_S62.f_A60[2]);
    af_r.f_A77[0] = (int32_t)(p_P3.f_A20[0].f_A18[1]);
    af_r.f_A77[1] = (int32_t)(p_P3.f_A20[0].f_A18[1]);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_L0, &af_b, 4); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_L1, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_L2, &af_b, 4); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_L3, &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_L5, &af_b, 8); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_L6, &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_A9[0].f_L7, &af_b, 4); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A20[0].f_A13[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A20[0].f_A13[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A20[0].f_A13[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A20[0].f_A15[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A20[0].f_A15[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_A20[0].f_A15[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A20[0].f_A15[3], &af_b, 2); }
    { uint64_t af_b = 0x00000000c0400000ULL; memcpy(&(*dst).f_A20[0].f_L16, &af_b, 4); }
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst).f_A20[0].f_A18[0], &af_b, 8); }
    { uint64_t af_b = 0x4030000000000000ULL; memcpy(&(*dst).f_A20[0].f_A18[1], &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_L22, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A24[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_A24[1], &af_b, 1); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S30.f_S28.f_L26, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S30.f_S28.f_L27, &af_b, 4); }
    { uint64_t af_b = 0x0000000042c80000ULL; memcpy(&(*dst).f_S30.f_L29, &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_L31, &af_b, 4); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_L32, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L33, &af_b, 1); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_L35, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S43.f_S42.f_A37[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S43.f_S42.f_A37[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S43.f_S42.f_A37[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S43.f_S42.f_A39[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S43.f_S42.f_A39[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S43.f_S42.f_A39[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S43.f_S42.f_A39[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_S43.f_S42.f_A41[0], &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S43.f_S42.f_A41[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S43.f_S42.f_A41[2], &af_b, 2); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x000000003e000000ULL; memcpy(&(*dst).f_A50[0].f_A47[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A50[0].f_A47[1], &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_A50[0].f_A47[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A50[0].f_L48, &af_b, 4); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_A50[1].f_A47[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000041fd0000ULL; memcpy(&(*dst).f_A50[1].f_A47[1], &af_b, 4); }
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_A50[1].f_A47[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A50[1].f_L48, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L51, &af_b, 8); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A53[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A53[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A53[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A53[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A55[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_A55[1], &af_b, 2); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_L56, &af_b, 4); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst).f_S62.f_A60[0], &af_b, 8); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_S62.f_A60[1], &af_b, 8); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_S62.f_A60[2], &af_b, 8); }
    { uint64_t af_b = 0x4040200000000000ULL; memcpy(&(*dst).f_S62.f_A60[3], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S62.f_L61, &af_b, 1); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_L63, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L64, &af_b, 2); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A66[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A66[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A66[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A66[3], &af_b, 1); }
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
    printf("AFCASE r12345-022\n");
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
    af_argtypes[0] = &af_ffi_S4;
    af_argtypes[1] = &af_ffi_S10;
    af_argtypes[2] = &ffi_type_float;
    af_argtypes[3] = &af_ffi_S21;
    af_argtypes[4] = &af_ffi_S25;
    af_argtypes[5] = &af_ffi_S34;
    af_argtypes[6] = &af_ffi_S44;
    af_argtypes[7] = &ffi_type_double;
    af_argtypes[8] = &af_ffi_S57;
    af_argtypes[9] = &ffi_type_uint64;
    af_argtypes[10] = &af_ffi_S67;
    af_argtypes[11] = NULL;
    ffi_type *af_rtype = &af_ffi_S78;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A69[0], 8); memcpy(&af_w, &af_exp.f_A69[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L68[0] path=RET/S78/A69[0]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A69[1], 8); memcpy(&af_w, &af_exp.f_A69[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L68[1] path=RET/S78/A69[1]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A69[2], 8); memcpy(&af_w, &af_exp.f_A69[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L68[2] path=RET/S78/A69[2]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A71[0], 8); memcpy(&af_w, &af_exp.f_A71[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L70[0] path=RET/S78/A71[0]/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A71[1], 8); memcpy(&af_w, &af_exp.f_A71[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L70[1] path=RET/S78/A71[1]/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L72, 8); memcpy(&af_w, &af_exp.f_L72, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L72 path=RET/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L73, 8); memcpy(&af_w, &af_exp.f_L73, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L73 path=RET/S78/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A75[0], 4); memcpy(&af_w, &af_exp.f_A75[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L74[0] path=RET/S78/A75[0]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A75[1], 4); memcpy(&af_w, &af_exp.f_A75[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L74[1] path=RET/S78/A75[1]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A75[2], 4); memcpy(&af_w, &af_exp.f_A75[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L74[2] path=RET/S78/A75[2]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A75[3], 4); memcpy(&af_w, &af_exp.f_A75[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L74[3] path=RET/S78/A75[3]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A77[0], 4); memcpy(&af_w, &af_exp.f_A77[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L76[0] path=RET/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A77[1], 4); memcpy(&af_w, &af_exp.f_A77[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L76[1] path=RET/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 4); memcpy(&af_w, &af_wc_P0.v.f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S4/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L1, 8); memcpy(&af_w, &af_wc_P0.v.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P0/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L2, 4); memcpy(&af_w, &af_wc_P0.v.f_L2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P0/S4/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L3, 8); memcpy(&af_w, &af_wc_P0.v.f_L3, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P0/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L5, 8); memcpy(&af_w, &af_wc_P1.v.f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P1/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L6, 4); memcpy(&af_w, &af_wc_P1.v.f_L6, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=P1/S10/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A9[0].f_L7, 4); memcpy(&af_w, &af_wc_P1.v.f_A9[0].f_L7, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[0] path=P1/S10/A9[0]/S8/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 4); memcpy(&af_w, &af_wc_P2.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P2/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A13[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A13[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][0] path=P3/S21/A20[0]/S19/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A13[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A13[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][1] path=P3/S21/A20[0]/S19/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A13[2], 4); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A13[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][2] path=P3/S21/A20[0]/S19/A13[2]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A15[0], 2); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A15[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][0] path=P3/S21/A20[0]/S19/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A15[1], 2); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A15[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][1] path=P3/S21/A20[0]/S19/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A15[2], 2); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A15[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][2] path=P3/S21/A20[0]/S19/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A15[3], 2); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A15[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][3] path=P3/S21/A20[0]/S19/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_L16, 4); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[0] path=P3/S21/A20[0]/S19/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A18[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A18[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0][0] path=P3/S21/A20[0]/S19/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A18[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A20[0].f_A18[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0][1] path=P3/S21/A20[0]/S19/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L22, 4); memcpy(&af_w, &af_wc_P4.v.f_L22, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=P4/S25/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A24[0], 1); memcpy(&af_w, &af_wc_P4.v.f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0] path=P4/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A24[1], 1); memcpy(&af_w, &af_wc_P4.v.f_A24[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1] path=P4/S25/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S30.f_S28.f_L26, 2); memcpy(&af_w, &af_wc_P5.v.f_S30.f_S28.f_L26, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P5/S34/S30/S28/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S30.f_S28.f_L27, 4); memcpy(&af_w, &af_wc_P5.v.f_S30.f_S28.f_L27, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P5/S34/S30/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S30.f_L29, 4); memcpy(&af_w, &af_wc_P5.v.f_S30.f_L29, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P5/S34/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L31, 4); memcpy(&af_w, &af_wc_P5.v.f_L31, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=P5/S34/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L32, 8); memcpy(&af_w, &af_wc_P5.v.f_L32, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P5/S34/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L33, 1); memcpy(&af_w, &af_wc_P5.v.f_L33, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P5/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L35, 8); memcpy(&af_w, &af_wc_P6.v.f_L35, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P6/S44/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A37[0], 8); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A37[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=P6/S44/S43/S42/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A37[1], 8); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A37[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[1] path=P6/S44/S43/S42/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A37[2], 8); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A37[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[2] path=P6/S44/S43/S42/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A39[0], 1); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A39[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[0] path=P6/S44/S43/S42/A39[0]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A39[1], 1); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A39[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[1] path=P6/S44/S43/S42/A39[1]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A39[2], 1); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A39[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[2] path=P6/S44/S43/S42/A39[2]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A39[3], 1); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A39[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[3] path=P6/S44/S43/S42/A39[3]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A41[0], 2); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A41[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=P6/S44/S43/S42/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A41[1], 2); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A41[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[1] path=P6/S44/S43/S42/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A41[2], 2); memcpy(&af_w, &af_wc_P6.v.f_S43.f_S42.f_A41[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[2] path=P6/S44/S43/S42/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 8); memcpy(&af_w, &af_wc_P7.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=P7/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[0].f_A47[0], 4); memcpy(&af_w, &af_wc_P8.v.f_A50[0].f_A47[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0][0] path=P8/S57/A50[0]/S49/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[0].f_A47[1], 4); memcpy(&af_w, &af_wc_P8.v.f_A50[0].f_A47[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0][1] path=P8/S57/A50[0]/S49/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[0].f_A47[2], 4); memcpy(&af_w, &af_wc_P8.v.f_A50[0].f_A47[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0][2] path=P8/S57/A50[0]/S49/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[0].f_L48, 4); memcpy(&af_w, &af_wc_P8.v.f_A50[0].f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0] path=P8/S57/A50[0]/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[1].f_A47[0], 4); memcpy(&af_w, &af_wc_P8.v.f_A50[1].f_A47[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1][0] path=P8/S57/A50[1]/S49/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[1].f_A47[1], 4); memcpy(&af_w, &af_wc_P8.v.f_A50[1].f_A47[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1][1] path=P8/S57/A50[1]/S49/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[1].f_A47[2], 4); memcpy(&af_w, &af_wc_P8.v.f_A50[1].f_A47[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1][2] path=P8/S57/A50[1]/S49/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[1].f_L48, 4); memcpy(&af_w, &af_wc_P8.v.f_A50[1].f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[1] path=P8/S57/A50[1]/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L51, 8); memcpy(&af_w, &af_wc_P8.v.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=P8/S57/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A53[0], 4); memcpy(&af_w, &af_wc_P8.v.f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0] path=P8/S57/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A53[1], 4); memcpy(&af_w, &af_wc_P8.v.f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[1] path=P8/S57/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A53[2], 4); memcpy(&af_w, &af_wc_P8.v.f_A53[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[2] path=P8/S57/A53[2]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A53[3], 4); memcpy(&af_w, &af_wc_P8.v.f_A53[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[3] path=P8/S57/A53[3]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A55[0], 2); memcpy(&af_w, &af_wc_P8.v.f_A55[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=P8/S57/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A55[1], 2); memcpy(&af_w, &af_wc_P8.v.f_A55[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[1] path=P8/S57/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L56, 4); memcpy(&af_w, &af_wc_P8.v.f_L56, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=P8/S57/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 8); memcpy(&af_w, &af_wc_P9.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=P9/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_A60[0], 8); memcpy(&af_w, &af_wc_P10.v.f_S62.f_A60[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[0] path=P10/S67/S62/A60[0]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_A60[1], 8); memcpy(&af_w, &af_wc_P10.v.f_S62.f_A60[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[1] path=P10/S67/S62/A60[1]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_A60[2], 8); memcpy(&af_w, &af_wc_P10.v.f_S62.f_A60[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[2] path=P10/S67/S62/A60[2]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_A60[3], 8); memcpy(&af_w, &af_wc_P10.v.f_S62.f_A60[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[3] path=P10/S67/S62/A60[3]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_L61, 1); memcpy(&af_w, &af_wc_P10.v.f_S62.f_L61, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=P10/S67/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L63, 2); memcpy(&af_w, &af_wc_P10.v.f_L63, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63 path=P10/S67/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L64, 2); memcpy(&af_w, &af_wc_P10.v.f_L64, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L64 path=P10/S67/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0], 1); memcpy(&af_w, &af_wc_P10.v.f_A66[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[0] path=P10/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1], 1); memcpy(&af_w, &af_wc_P10.v.f_A66[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[1] path=P10/S67/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[2], 1); memcpy(&af_w, &af_wc_P10.v.f_A66[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[2] path=P10/S67/A66[2]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[3], 1); memcpy(&af_w, &af_wc_P10.v.f_A66[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[3] path=P10/S67/A66[3]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S4/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L1, 8); memcpy(&af_w, &af_wp_P0.v.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P0/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L2, 4); memcpy(&af_w, &af_wp_P0.v.f_L2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P0/S4/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L3, 8); memcpy(&af_w, &af_wp_P0.v.f_L3, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P0/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P1/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L6, 4); memcpy(&af_w, &af_wp_P1.v.f_L6, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=preserve:P1/S10/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A9[0].f_L7, 4); memcpy(&af_w, &af_wp_P1.v.f_A9[0].f_L7, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[0] path=preserve:P1/S10/A9[0]/S8/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 4); memcpy(&af_w, &af_wp_P2.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P2/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A13[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A13[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][0] path=preserve:P3/S21/A20[0]/S19/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A13[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A13[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][1] path=preserve:P3/S21/A20[0]/S19/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A13[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A13[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0][2] path=preserve:P3/S21/A20[0]/S19/A13[2]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A15[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A15[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][0] path=preserve:P3/S21/A20[0]/S19/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A15[1], 2); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A15[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][1] path=preserve:P3/S21/A20[0]/S19/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A15[2], 2); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A15[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][2] path=preserve:P3/S21/A20[0]/S19/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A15[3], 2); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A15[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0][3] path=preserve:P3/S21/A20[0]/S19/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_L16, 4); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[0] path=preserve:P3/S21/A20[0]/S19/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A18[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A18[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0][0] path=preserve:P3/S21/A20[0]/S19/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A20[0].f_A18[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A18[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0][1] path=preserve:P3/S21/A20[0]/S19/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L22, 4); memcpy(&af_w, &af_wp_P4.v.f_L22, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=preserve:P4/S25/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A24[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0] path=preserve:P4/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A24[1], 1); memcpy(&af_w, &af_wp_P4.v.f_A24[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1] path=preserve:P4/S25/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S30.f_S28.f_L26, 2); memcpy(&af_w, &af_wp_P5.v.f_S30.f_S28.f_L26, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P5/S34/S30/S28/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S30.f_S28.f_L27, 4); memcpy(&af_w, &af_wp_P5.v.f_S30.f_S28.f_L27, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P5/S34/S30/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S30.f_L29, 4); memcpy(&af_w, &af_wp_P5.v.f_S30.f_L29, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P5/S34/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L31, 4); memcpy(&af_w, &af_wp_P5.v.f_L31, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=preserve:P5/S34/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L32, 8); memcpy(&af_w, &af_wp_P5.v.f_L32, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P5/S34/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L33, 1); memcpy(&af_w, &af_wp_P5.v.f_L33, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P5/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L35, 8); memcpy(&af_w, &af_wp_P6.v.f_L35, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P6/S44/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A37[0], 8); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A37[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=preserve:P6/S44/S43/S42/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A37[1], 8); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A37[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[1] path=preserve:P6/S44/S43/S42/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A37[2], 8); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A37[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[2] path=preserve:P6/S44/S43/S42/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A39[0], 1); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A39[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[0] path=preserve:P6/S44/S43/S42/A39[0]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A39[1], 1); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A39[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[1] path=preserve:P6/S44/S43/S42/A39[1]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A39[2], 1); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A39[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[2] path=preserve:P6/S44/S43/S42/A39[2]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A39[3], 1); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A39[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[3] path=preserve:P6/S44/S43/S42/A39[3]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A41[0], 2); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A41[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=preserve:P6/S44/S43/S42/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A41[1], 2); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A41[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[1] path=preserve:P6/S44/S43/S42/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S43.f_S42.f_A41[2], 2); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A41[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[2] path=preserve:P6/S44/S43/S42/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 8); memcpy(&af_w, &af_wp_P7.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=preserve:P7/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A50[0].f_A47[0], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[0].f_A47[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0][0] path=preserve:P8/S57/A50[0]/S49/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A50[0].f_A47[1], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[0].f_A47[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0][1] path=preserve:P8/S57/A50[0]/S49/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A50[0].f_A47[2], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[0].f_A47[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0][2] path=preserve:P8/S57/A50[0]/S49/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A50[0].f_L48, 4); memcpy(&af_w, &af_wp_P8.v.f_A50[0].f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0] path=preserve:P8/S57/A50[0]/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A50[1].f_A47[0], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[1].f_A47[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1][0] path=preserve:P8/S57/A50[1]/S49/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A50[1].f_A47[1], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[1].f_A47[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1][1] path=preserve:P8/S57/A50[1]/S49/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A50[1].f_A47[2], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[1].f_A47[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1][2] path=preserve:P8/S57/A50[1]/S49/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A50[1].f_L48, 4); memcpy(&af_w, &af_wp_P8.v.f_A50[1].f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[1] path=preserve:P8/S57/A50[1]/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L51, 8); memcpy(&af_w, &af_wp_P8.v.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=preserve:P8/S57/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A53[0], 4); memcpy(&af_w, &af_wp_P8.v.f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0] path=preserve:P8/S57/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A53[1], 4); memcpy(&af_w, &af_wp_P8.v.f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[1] path=preserve:P8/S57/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A53[2], 4); memcpy(&af_w, &af_wp_P8.v.f_A53[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[2] path=preserve:P8/S57/A53[2]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A53[3], 4); memcpy(&af_w, &af_wp_P8.v.f_A53[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[3] path=preserve:P8/S57/A53[3]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A55[0], 2); memcpy(&af_w, &af_wp_P8.v.f_A55[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=preserve:P8/S57/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A55[1], 2); memcpy(&af_w, &af_wp_P8.v.f_A55[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[1] path=preserve:P8/S57/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L56, 4); memcpy(&af_w, &af_wp_P8.v.f_L56, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=preserve:P8/S57/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v, 8); memcpy(&af_w, &af_wp_P9.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=preserve:P9/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S62.f_A60[0], 8); memcpy(&af_w, &af_wp_P10.v.f_S62.f_A60[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[0] path=preserve:P10/S67/S62/A60[0]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S62.f_A60[1], 8); memcpy(&af_w, &af_wp_P10.v.f_S62.f_A60[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[1] path=preserve:P10/S67/S62/A60[1]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S62.f_A60[2], 8); memcpy(&af_w, &af_wp_P10.v.f_S62.f_A60[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[2] path=preserve:P10/S67/S62/A60[2]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S62.f_A60[3], 8); memcpy(&af_w, &af_wp_P10.v.f_S62.f_A60[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[3] path=preserve:P10/S67/S62/A60[3]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S62.f_L61, 1); memcpy(&af_w, &af_wp_P10.v.f_S62.f_L61, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=preserve:P10/S67/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L63, 2); memcpy(&af_w, &af_wp_P10.v.f_L63, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63 path=preserve:P10/S67/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L64, 2); memcpy(&af_w, &af_wp_P10.v.f_L64, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L64 path=preserve:P10/S67/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[0], 1); memcpy(&af_w, &af_wp_P10.v.f_A66[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[0] path=preserve:P10/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[1], 1); memcpy(&af_w, &af_wp_P10.v.f_A66[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[1] path=preserve:P10/S67/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[2], 1); memcpy(&af_w, &af_wp_P10.v.f_A66[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[2] path=preserve:P10/S67/A66[2]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A66[3], 1); memcpy(&af_w, &af_wp_P10.v.f_A66[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[3] path=preserve:P10/S67/A66[3]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A69[0], 8); memcpy(&af_w, &af_exp.f_A69[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L68[0] path=RET/S78/A69[0]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A69[1], 8); memcpy(&af_w, &af_exp.f_A69[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L68[1] path=RET/S78/A69[1]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A69[2], 8); memcpy(&af_w, &af_exp.f_A69[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L68[2] path=RET/S78/A69[2]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A71[0], 8); memcpy(&af_w, &af_exp.f_A71[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L70[0] path=RET/S78/A71[0]/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A71[1], 8); memcpy(&af_w, &af_exp.f_A71[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L70[1] path=RET/S78/A71[1]/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L72, 8); memcpy(&af_w, &af_exp.f_L72, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L72 path=RET/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L73, 8); memcpy(&af_w, &af_exp.f_L73, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L73 path=RET/S78/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[0], 4); memcpy(&af_w, &af_exp.f_A75[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L74[0] path=RET/S78/A75[0]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[1], 4); memcpy(&af_w, &af_exp.f_A75[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L74[1] path=RET/S78/A75[1]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[2], 4); memcpy(&af_w, &af_exp.f_A75[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L74[2] path=RET/S78/A75[2]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[3], 4); memcpy(&af_w, &af_exp.f_A75[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L74[3] path=RET/S78/A75[3]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A77[0], 4); memcpy(&af_w, &af_exp.f_A77[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L76[0] path=RET/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A77[1], 4); memcpy(&af_w, &af_exp.f_A77[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L76[1] path=RET/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 4); memcpy(&af_w, &af_wl_P0.v.f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S4/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L1, 8); memcpy(&af_w, &af_wl_P0.v.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P0/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L2, 4); memcpy(&af_w, &af_wl_P0.v.f_L2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P0/S4/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L3, 8); memcpy(&af_w, &af_wl_P0.v.f_L3, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P0/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L5, 8); memcpy(&af_w, &af_wl_P1.v.f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P1/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L6, 4); memcpy(&af_w, &af_wl_P1.v.f_L6, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=P1/S10/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A9[0].f_L7, 4); memcpy(&af_w, &af_wl_P1.v.f_A9[0].f_L7, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[0] path=P1/S10/A9[0]/S8/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 4); memcpy(&af_w, &af_wl_P2.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P2/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A13[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A13[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][0] path=P3/S21/A20[0]/S19/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A13[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A13[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][1] path=P3/S21/A20[0]/S19/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A13[2], 4); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A13[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][2] path=P3/S21/A20[0]/S19/A13[2]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A15[0], 2); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A15[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][0] path=P3/S21/A20[0]/S19/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A15[1], 2); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A15[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][1] path=P3/S21/A20[0]/S19/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A15[2], 2); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A15[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][2] path=P3/S21/A20[0]/S19/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A15[3], 2); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A15[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][3] path=P3/S21/A20[0]/S19/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_L16, 4); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[0] path=P3/S21/A20[0]/S19/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A18[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A18[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0][0] path=P3/S21/A20[0]/S19/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A20[0].f_A18[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A20[0].f_A18[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0][1] path=P3/S21/A20[0]/S19/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L22, 4); memcpy(&af_w, &af_wl_P4.v.f_L22, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=P4/S25/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A24[0], 1); memcpy(&af_w, &af_wl_P4.v.f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0] path=P4/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A24[1], 1); memcpy(&af_w, &af_wl_P4.v.f_A24[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1] path=P4/S25/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S30.f_S28.f_L26, 2); memcpy(&af_w, &af_wl_P5.v.f_S30.f_S28.f_L26, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P5/S34/S30/S28/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S30.f_S28.f_L27, 4); memcpy(&af_w, &af_wl_P5.v.f_S30.f_S28.f_L27, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P5/S34/S30/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S30.f_L29, 4); memcpy(&af_w, &af_wl_P5.v.f_S30.f_L29, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P5/S34/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L31, 4); memcpy(&af_w, &af_wl_P5.v.f_L31, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=P5/S34/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L32, 8); memcpy(&af_w, &af_wl_P5.v.f_L32, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P5/S34/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L33, 1); memcpy(&af_w, &af_wl_P5.v.f_L33, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P5/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L35, 8); memcpy(&af_w, &af_wl_P6.v.f_L35, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P6/S44/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A37[0], 8); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A37[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=P6/S44/S43/S42/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A37[1], 8); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A37[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[1] path=P6/S44/S43/S42/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A37[2], 8); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A37[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[2] path=P6/S44/S43/S42/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A39[0], 1); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A39[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[0] path=P6/S44/S43/S42/A39[0]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A39[1], 1); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A39[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[1] path=P6/S44/S43/S42/A39[1]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A39[2], 1); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A39[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[2] path=P6/S44/S43/S42/A39[2]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A39[3], 1); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A39[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[3] path=P6/S44/S43/S42/A39[3]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A41[0], 2); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A41[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=P6/S44/S43/S42/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A41[1], 2); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A41[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[1] path=P6/S44/S43/S42/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S43.f_S42.f_A41[2], 2); memcpy(&af_w, &af_wl_P6.v.f_S43.f_S42.f_A41[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[2] path=P6/S44/S43/S42/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 8); memcpy(&af_w, &af_wl_P7.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=P7/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[0].f_A47[0], 4); memcpy(&af_w, &af_wl_P8.v.f_A50[0].f_A47[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0][0] path=P8/S57/A50[0]/S49/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[0].f_A47[1], 4); memcpy(&af_w, &af_wl_P8.v.f_A50[0].f_A47[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0][1] path=P8/S57/A50[0]/S49/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[0].f_A47[2], 4); memcpy(&af_w, &af_wl_P8.v.f_A50[0].f_A47[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0][2] path=P8/S57/A50[0]/S49/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[0].f_L48, 4); memcpy(&af_w, &af_wl_P8.v.f_A50[0].f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0] path=P8/S57/A50[0]/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[1].f_A47[0], 4); memcpy(&af_w, &af_wl_P8.v.f_A50[1].f_A47[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1][0] path=P8/S57/A50[1]/S49/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[1].f_A47[1], 4); memcpy(&af_w, &af_wl_P8.v.f_A50[1].f_A47[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1][1] path=P8/S57/A50[1]/S49/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[1].f_A47[2], 4); memcpy(&af_w, &af_wl_P8.v.f_A50[1].f_A47[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1][2] path=P8/S57/A50[1]/S49/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A50[1].f_L48, 4); memcpy(&af_w, &af_wl_P8.v.f_A50[1].f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[1] path=P8/S57/A50[1]/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L51, 8); memcpy(&af_w, &af_wl_P8.v.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=P8/S57/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A53[0], 4); memcpy(&af_w, &af_wl_P8.v.f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0] path=P8/S57/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A53[1], 4); memcpy(&af_w, &af_wl_P8.v.f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[1] path=P8/S57/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A53[2], 4); memcpy(&af_w, &af_wl_P8.v.f_A53[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[2] path=P8/S57/A53[2]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A53[3], 4); memcpy(&af_w, &af_wl_P8.v.f_A53[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[3] path=P8/S57/A53[3]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A55[0], 2); memcpy(&af_w, &af_wl_P8.v.f_A55[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=P8/S57/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A55[1], 2); memcpy(&af_w, &af_wl_P8.v.f_A55[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[1] path=P8/S57/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L56, 4); memcpy(&af_w, &af_wl_P8.v.f_L56, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=P8/S57/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 8); memcpy(&af_w, &af_wl_P9.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=P9/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_A60[0], 8); memcpy(&af_w, &af_wl_P10.v.f_S62.f_A60[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[0] path=P10/S67/S62/A60[0]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_A60[1], 8); memcpy(&af_w, &af_wl_P10.v.f_S62.f_A60[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[1] path=P10/S67/S62/A60[1]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_A60[2], 8); memcpy(&af_w, &af_wl_P10.v.f_S62.f_A60[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[2] path=P10/S67/S62/A60[2]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_A60[3], 8); memcpy(&af_w, &af_wl_P10.v.f_S62.f_A60[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[3] path=P10/S67/S62/A60[3]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S62.f_L61, 1); memcpy(&af_w, &af_wl_P10.v.f_S62.f_L61, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=P10/S67/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L63, 2); memcpy(&af_w, &af_wl_P10.v.f_L63, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63 path=P10/S67/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L64, 2); memcpy(&af_w, &af_wl_P10.v.f_L64, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L64 path=P10/S67/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[0], 1); memcpy(&af_w, &af_wl_P10.v.f_A66[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[0] path=P10/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[1], 1); memcpy(&af_w, &af_wl_P10.v.f_A66[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[1] path=P10/S67/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[2], 1); memcpy(&af_w, &af_wl_P10.v.f_A66[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[2] path=P10/S67/A66[2]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A66[3], 1); memcpy(&af_w, &af_wl_P10.v.f_A66[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[3] path=P10/S67/A66[3]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S4/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L1, 8); memcpy(&af_w, &af_wp_P0.v.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P0/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L2, 4); memcpy(&af_w, &af_wp_P0.v.f_L2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P0/S4/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L3, 8); memcpy(&af_w, &af_wp_P0.v.f_L3, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P0/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P1/S10/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L6, 4); memcpy(&af_w, &af_wp_P1.v.f_L6, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=preserve-closure:P1/S10/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A9[0].f_L7, 4); memcpy(&af_w, &af_wp_P1.v.f_A9[0].f_L7, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[0] path=preserve-closure:P1/S10/A9[0]/S8/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 4); memcpy(&af_w, &af_wp_P2.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P2/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A13[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A13[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][0] path=preserve-closure:P3/S21/A20[0]/S19/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A13[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A13[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][1] path=preserve-closure:P3/S21/A20[0]/S19/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A13[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A13[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0][2] path=preserve-closure:P3/S21/A20[0]/S19/A13[2]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A15[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A15[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][0] path=preserve-closure:P3/S21/A20[0]/S19/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A15[1], 2); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A15[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][1] path=preserve-closure:P3/S21/A20[0]/S19/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A15[2], 2); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A15[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][2] path=preserve-closure:P3/S21/A20[0]/S19/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A15[3], 2); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A15[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0][3] path=preserve-closure:P3/S21/A20[0]/S19/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_L16, 4); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[0] path=preserve-closure:P3/S21/A20[0]/S19/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A18[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A18[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0][0] path=preserve-closure:P3/S21/A20[0]/S19/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A20[0].f_A18[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A20[0].f_A18[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0][1] path=preserve-closure:P3/S21/A20[0]/S19/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L22, 4); memcpy(&af_w, &af_wp_P4.v.f_L22, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=preserve-closure:P4/S25/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A24[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0] path=preserve-closure:P4/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A24[1], 1); memcpy(&af_w, &af_wp_P4.v.f_A24[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1] path=preserve-closure:P4/S25/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S30.f_S28.f_L26, 2); memcpy(&af_w, &af_wp_P5.v.f_S30.f_S28.f_L26, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P5/S34/S30/S28/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S30.f_S28.f_L27, 4); memcpy(&af_w, &af_wp_P5.v.f_S30.f_S28.f_L27, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P5/S34/S30/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S30.f_L29, 4); memcpy(&af_w, &af_wp_P5.v.f_S30.f_L29, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P5/S34/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L31, 4); memcpy(&af_w, &af_wp_P5.v.f_L31, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=preserve-closure:P5/S34/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L32, 8); memcpy(&af_w, &af_wp_P5.v.f_L32, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P5/S34/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L33, 1); memcpy(&af_w, &af_wp_P5.v.f_L33, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P5/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L35, 8); memcpy(&af_w, &af_wp_P6.v.f_L35, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P6/S44/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A37[0], 8); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A37[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=preserve-closure:P6/S44/S43/S42/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A37[1], 8); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A37[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[1] path=preserve-closure:P6/S44/S43/S42/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A37[2], 8); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A37[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[2] path=preserve-closure:P6/S44/S43/S42/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A39[0], 1); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A39[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[0] path=preserve-closure:P6/S44/S43/S42/A39[0]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A39[1], 1); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A39[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[1] path=preserve-closure:P6/S44/S43/S42/A39[1]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A39[2], 1); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A39[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[2] path=preserve-closure:P6/S44/S43/S42/A39[2]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A39[3], 1); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A39[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[3] path=preserve-closure:P6/S44/S43/S42/A39[3]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A41[0], 2); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A41[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=preserve-closure:P6/S44/S43/S42/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A41[1], 2); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A41[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[1] path=preserve-closure:P6/S44/S43/S42/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S43.f_S42.f_A41[2], 2); memcpy(&af_w, &af_wp_P6.v.f_S43.f_S42.f_A41[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[2] path=preserve-closure:P6/S44/S43/S42/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 8); memcpy(&af_w, &af_wp_P7.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=preserve-closure:P7/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A50[0].f_A47[0], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[0].f_A47[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0][0] path=preserve-closure:P8/S57/A50[0]/S49/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A50[0].f_A47[1], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[0].f_A47[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0][1] path=preserve-closure:P8/S57/A50[0]/S49/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A50[0].f_A47[2], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[0].f_A47[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0][2] path=preserve-closure:P8/S57/A50[0]/S49/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A50[0].f_L48, 4); memcpy(&af_w, &af_wp_P8.v.f_A50[0].f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0] path=preserve-closure:P8/S57/A50[0]/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A50[1].f_A47[0], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[1].f_A47[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1][0] path=preserve-closure:P8/S57/A50[1]/S49/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A50[1].f_A47[1], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[1].f_A47[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1][1] path=preserve-closure:P8/S57/A50[1]/S49/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A50[1].f_A47[2], 4); memcpy(&af_w, &af_wp_P8.v.f_A50[1].f_A47[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1][2] path=preserve-closure:P8/S57/A50[1]/S49/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A50[1].f_L48, 4); memcpy(&af_w, &af_wp_P8.v.f_A50[1].f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[1] path=preserve-closure:P8/S57/A50[1]/S49/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L51, 8); memcpy(&af_w, &af_wp_P8.v.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=preserve-closure:P8/S57/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A53[0], 4); memcpy(&af_w, &af_wp_P8.v.f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0] path=preserve-closure:P8/S57/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A53[1], 4); memcpy(&af_w, &af_wp_P8.v.f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[1] path=preserve-closure:P8/S57/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A53[2], 4); memcpy(&af_w, &af_wp_P8.v.f_A53[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[2] path=preserve-closure:P8/S57/A53[2]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A53[3], 4); memcpy(&af_w, &af_wp_P8.v.f_A53[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[3] path=preserve-closure:P8/S57/A53[3]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A55[0], 2); memcpy(&af_w, &af_wp_P8.v.f_A55[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=preserve-closure:P8/S57/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A55[1], 2); memcpy(&af_w, &af_wp_P8.v.f_A55[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[1] path=preserve-closure:P8/S57/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L56, 4); memcpy(&af_w, &af_wp_P8.v.f_L56, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=preserve-closure:P8/S57/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v, 8); memcpy(&af_w, &af_wp_P9.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=preserve-closure:P9/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S62.f_A60[0], 8); memcpy(&af_w, &af_wp_P10.v.f_S62.f_A60[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[0] path=preserve-closure:P10/S67/S62/A60[0]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S62.f_A60[1], 8); memcpy(&af_w, &af_wp_P10.v.f_S62.f_A60[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[1] path=preserve-closure:P10/S67/S62/A60[1]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S62.f_A60[2], 8); memcpy(&af_w, &af_wp_P10.v.f_S62.f_A60[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[2] path=preserve-closure:P10/S67/S62/A60[2]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S62.f_A60[3], 8); memcpy(&af_w, &af_wp_P10.v.f_S62.f_A60[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[3] path=preserve-closure:P10/S67/S62/A60[3]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S62.f_L61, 1); memcpy(&af_w, &af_wp_P10.v.f_S62.f_L61, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=preserve-closure:P10/S67/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L63, 2); memcpy(&af_w, &af_wp_P10.v.f_L63, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63 path=preserve-closure:P10/S67/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L64, 2); memcpy(&af_w, &af_wp_P10.v.f_L64, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L64 path=preserve-closure:P10/S67/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[0], 1); memcpy(&af_w, &af_wp_P10.v.f_A66[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[0] path=preserve-closure:P10/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[1], 1); memcpy(&af_w, &af_wp_P10.v.f_A66[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[1] path=preserve-closure:P10/S67/A66[1]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[2], 1); memcpy(&af_w, &af_wp_P10.v.f_A66[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[2] path=preserve-closure:P10/S67/A66[2]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A66[3], 1); memcpy(&af_w, &af_wp_P10.v.f_A66[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[3] path=preserve-closure:P10/S67/A66[3]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A69[0], 8); memcpy(&af_w, &af_exp.f_A69[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L68[0] path=RET/S78/A69[0]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A69[1], 8); memcpy(&af_w, &af_exp.f_A69[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L68[1] path=RET/S78/A69[1]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A69[2], 8); memcpy(&af_w, &af_exp.f_A69[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L68[2] path=RET/S78/A69[2]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A71[0], 8); memcpy(&af_w, &af_exp.f_A71[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L70[0] path=RET/S78/A71[0]/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A71[1], 8); memcpy(&af_w, &af_exp.f_A71[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L70[1] path=RET/S78/A71[1]/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L72, 8); memcpy(&af_w, &af_exp.f_L72, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L72 path=RET/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L73, 8); memcpy(&af_w, &af_exp.f_L73, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L73 path=RET/S78/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A75[0], 4); memcpy(&af_w, &af_exp.f_A75[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L74[0] path=RET/S78/A75[0]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A75[1], 4); memcpy(&af_w, &af_exp.f_A75[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L74[1] path=RET/S78/A75[1]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A75[2], 4); memcpy(&af_w, &af_exp.f_A75[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L74[2] path=RET/S78/A75[2]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A75[3], 4); memcpy(&af_w, &af_exp.f_A75[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L74[3] path=RET/S78/A75[3]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A77[0], 4); memcpy(&af_w, &af_exp.f_A77[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L76[0] path=RET/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A77[1], 4); memcpy(&af_w, &af_exp.f_A77[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L76[1] path=RET/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A69[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A69[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L68[0] path=cross:RET/S78/A69[0]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A69[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A69[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L68[1] path=cross:RET/S78/A69[1]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A69[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A69[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L68[2] path=cross:RET/S78/A69[2]/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A71[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A71[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L70[0] path=cross:RET/S78/A71[0]/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A71[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A71[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L70[1] path=cross:RET/S78/A71[1]/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L72, 8); memcpy(&af_w, &af_rc_cl.v.f_L72, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L72 path=cross:RET/S78/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L73, 8); memcpy(&af_w, &af_rc_cl.v.f_L73, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L73 path=cross:RET/S78/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A75[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L74[0] path=cross:RET/S78/A75[0]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A75[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L74[1] path=cross:RET/S78/A75[1]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A75[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L74[2] path=cross:RET/S78/A75[2]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A75[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A75[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L74[3] path=cross:RET/S78/A75[3]/L74 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A77[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A77[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L76[0] path=cross:RET/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A77[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A77[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L76[1] path=cross:RET/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
