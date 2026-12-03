/* AUTO-GENERATED two-direction oracle worker for case r2026-013. */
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

static ffi_type *af_ffi_S3_el[] = {
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S3 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S3_el };

static ffi_type *af_ffi_S14_el[] = {
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S14 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S14_el };

static ffi_type *af_ffi_S20_el[] = {
    &af_ffi_S14,
    &ffi_type_sint32,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S20 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S20_el };

static ffi_type *af_ffi_S21_el[] = {
    &af_ffi_S3,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_double,
    &af_ffi_S20,
    NULL
};
static ffi_type af_ffi_S21 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S21_el };

static ffi_type *af_ffi_S26_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S26 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S26_el };

static ffi_type *af_ffi_S28_el[] = {
    &ffi_type_uint64,
    &af_ffi_S26,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S28 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S28_el };

static ffi_type *af_ffi_S34_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S34 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S34_el };

static ffi_type *af_ffi_S35_el[] = {
    &ffi_type_double,
    &ffi_type_uint64,
    &af_ffi_S34,
    NULL
};
static ffi_type af_ffi_S35 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S35_el };

static ffi_type *af_ffi_S38_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S38 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S38_el };

static ffi_type *af_ffi_S42_el[] = {
    &af_ffi_S35,
    &af_ffi_S38,
    &ffi_type_sint8,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S42 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S42_el };

static ffi_type *af_ffi_S56_el[] = {
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S56 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S56_el };

static ffi_type *af_ffi_S58_el[] = {
    &ffi_type_double,
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_double,
    &af_ffi_S56,
    &af_ffi_S56,
    &af_ffi_S56,
    &af_ffi_S56,
    NULL
};
static ffi_type af_ffi_S58 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S58_el };

static ffi_type *af_ffi_S64_el[] = {
    &ffi_type_uint16,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S64 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S64_el };

static ffi_type *af_ffi_S65_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint32,
    &ffi_type_sint8,
    &af_ffi_S64,
    NULL
};
static ffi_type af_ffi_S65 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S65_el };

static void af_emit_ffi_layout(void) {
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S3, af_off);
        printf("FL S3 %zu %u\n", (size_t)af_ffi_S3.size, (unsigned)af_ffi_S3.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S3.elements[af_i] != NULL) {
                printf("FO S3 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S3 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S20, af_off);
        printf("FL S20 %zu %u\n", (size_t)af_ffi_S20.size, (unsigned)af_ffi_S20.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S20.elements[af_i] != NULL) {
                printf("FO S20 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S20 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S26, af_off);
        printf("FL S26 %zu %u\n", (size_t)af_ffi_S26.size, (unsigned)af_ffi_S26.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S26.elements[af_i] != NULL) {
                printf("FO S26 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S26 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S56, af_off);
        printf("FL S56 %zu %u\n", (size_t)af_ffi_S56.size, (unsigned)af_ffi_S56.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S56.elements[af_i] != NULL) {
                printf("FO S56 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S56 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    af_R_t af_r;
    af_r.f_L59 = (int8_t)(p_P4.f_S35.f_L30);
    af_r.f_L60 = (int32_t)(p_P3.f_S26.f_L25);
    af_r.f_L61 = (int8_t)((p_P10.f_A57[3].f_L52) + (p_P10.f_A57[3].f_A54[0]));
    af_r.f_S64.f_L62 = (uint16_t)((p_P4.f_S35.f_L30) + (p_P0.f_A4[0].f_A2[1]));
    af_r.f_S64.f_L63 = (float)(p_P4.f_S35.f_S34.f_A32[0]);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000042c80000ULL; memcpy(&(*dst).f_A4[0].f_L0, &af_b, 4); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_A4[0].f_A2[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_A4[0].f_A2[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_A4[0].f_A2[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A4[0].f_A2[3], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A6[0], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A6[1], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_A6[2], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_A6[3], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_L7, &af_b, 8); }
    { uint64_t af_b = 0x4020000000000000ULL; memcpy(&(*dst).f_L8, &af_b, 8); }
    { uint64_t af_b = 0x4040000000000000ULL; memcpy(&(*dst).f_S20.f_S14.f_L9, &af_b, 8); }
    { uint64_t af_b = 0x0000000042000000ULL; memcpy(&(*dst).f_S20.f_S14.f_L10, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S20.f_S14.f_A12[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S20.f_S14.f_A12[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S20.f_S14.f_A12[2], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S20.f_S14.f_L13, &af_b, 2); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_S20.f_L15, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S20.f_A17[0], &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S20.f_A17[1], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S20.f_A17[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_S20.f_L18, &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S20.f_L19, &af_b, 4); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L24, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_S26.f_L25, &af_b, 4); }
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst).f_L27, &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_S35.f_L29, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S35.f_L30, &af_b, 8); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_S35.f_S34.f_A32[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000bf000000ULL; memcpy(&(*dst).f_S35.f_S34.f_A32[1], &af_b, 4); }
    { uint64_t af_b = 0x4038c00000000000ULL; memcpy(&(*dst).f_S35.f_S34.f_L33, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S38.f_A37[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S38.f_A37[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S38.f_A37[2], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A40[0], &af_b, 1); }
    { uint64_t af_b = 0xc000000000000000ULL; memcpy(&(*dst).f_L41, &af_b, 8); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0xbfe0000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000040000000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_L48, &af_b, 8); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_L49, &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_L50, &af_b, 4); }
    { uint64_t af_b = 0x4030000000000000ULL; memcpy(&(*dst).f_L51, &af_b, 8); }
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst).f_A57[0].f_L52, &af_b, 8); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_A57[0].f_A54[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A57[0].f_L55, &af_b, 4); }
    { uint64_t af_b = 0x4059000000000000ULL; memcpy(&(*dst).f_A57[1].f_L52, &af_b, 8); }
    { uint64_t af_b = 0x0000000041fd0000ULL; memcpy(&(*dst).f_A57[1].f_A54[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A57[1].f_L55, &af_b, 4); }
    { uint64_t af_b = 0x4030000000000000ULL; memcpy(&(*dst).f_A57[2].f_L52, &af_b, 8); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_A57[2].f_A54[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A57[2].f_L55, &af_b, 4); }
    { uint64_t af_b = 0x4004000000000000ULL; memcpy(&(*dst).f_A57[3].f_L52, &af_b, 8); }
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_A57[3].f_A54[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A57[3].f_L55, &af_b, 4); }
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
    printf("AFCASE r2026-013\n");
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
    af_argtypes[0] = &af_ffi_S21;
    af_argtypes[1] = &ffi_type_sint32;
    af_argtypes[2] = &ffi_type_uint16;
    af_argtypes[3] = &af_ffi_S28;
    af_argtypes[4] = &af_ffi_S42;
    af_argtypes[5] = &ffi_type_uint16;
    af_argtypes[6] = &ffi_type_sint8;
    af_argtypes[7] = &ffi_type_double;
    af_argtypes[8] = &ffi_type_float;
    af_argtypes[9] = &ffi_type_uint16;
    af_argtypes[10] = &af_ffi_S58;
    af_argtypes[11] = NULL;
    ffi_type *af_rtype = &af_ffi_S65;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L59, 1); memcpy(&af_w, &af_exp.f_L59, 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L59 path=RET/S65/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L60, 4); memcpy(&af_w, &af_exp.f_L60, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L60 path=RET/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L61, 1); memcpy(&af_w, &af_exp.f_L61, 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L61 path=RET/S65/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_S64.f_L62, 2); memcpy(&af_w, &af_exp.f_S64.f_L62, 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L62 path=RET/S65/S64/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_S64.f_L63, 4); memcpy(&af_w, &af_exp.f_S64.f_L63, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L63 path=RET/S65/S64/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_L0, 4); memcpy(&af_w, &af_wc_P0.v.f_A4[0].f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0[0] path=P0/S21/A4[0]/S3/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_A2[0], 2); memcpy(&af_w, &af_wc_P0.v.f_A4[0].f_A2[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][0] path=P0/S21/A4[0]/S3/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_A2[1], 2); memcpy(&af_w, &af_wc_P0.v.f_A4[0].f_A2[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][1] path=P0/S21/A4[0]/S3/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_A2[2], 2); memcpy(&af_w, &af_wc_P0.v.f_A4[0].f_A2[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][2] path=P0/S21/A4[0]/S3/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_A2[3], 2); memcpy(&af_w, &af_wc_P0.v.f_A4[0].f_A2[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][3] path=P0/S21/A4[0]/S3/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[0], 8); memcpy(&af_w, &af_wc_P0.v.f_A6[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P0/S21/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[1], 8); memcpy(&af_w, &af_wc_P0.v.f_A6[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=P0/S21/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[2], 8); memcpy(&af_w, &af_wc_P0.v.f_A6[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2] path=P0/S21/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[3], 8); memcpy(&af_w, &af_wc_P0.v.f_A6[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[3] path=P0/S21/A6[3]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L7, 8); memcpy(&af_w, &af_wc_P0.v.f_L7, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P0/S21/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L8, 8); memcpy(&af_w, &af_wc_P0.v.f_L8, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P0/S21/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_L9, 8); memcpy(&af_w, &af_wc_P0.v.f_S20.f_S14.f_L9, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=P0/S21/S20/S14/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_L10, 4); memcpy(&af_w, &af_wc_P0.v.f_S20.f_S14.f_L10, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=P0/S21/S20/S14/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_A12[0], 2); memcpy(&af_w, &af_wc_P0.v.f_S20.f_S14.f_A12[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=P0/S21/S20/S14/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_A12[1], 2); memcpy(&af_w, &af_wc_P0.v.f_S20.f_S14.f_A12[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=P0/S21/S20/S14/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_A12[2], 2); memcpy(&af_w, &af_wc_P0.v.f_S20.f_S14.f_A12[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[2] path=P0/S21/S20/S14/A12[2]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_L13, 2); memcpy(&af_w, &af_wc_P0.v.f_S20.f_S14.f_L13, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P0/S21/S20/S14/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_L15, 4); memcpy(&af_w, &af_wc_P0.v.f_S20.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=P0/S21/S20/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_A17[0], 8); memcpy(&af_w, &af_wc_P0.v.f_S20.f_A17[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[0] path=P0/S21/S20/A17[0]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_A17[1], 8); memcpy(&af_w, &af_wc_P0.v.f_S20.f_A17[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[1] path=P0/S21/S20/A17[1]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_A17[2], 8); memcpy(&af_w, &af_wc_P0.v.f_S20.f_A17[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[2] path=P0/S21/S20/A17[2]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_L18, 4); memcpy(&af_w, &af_wc_P0.v.f_S20.f_L18, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=P0/S21/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_L19, 4); memcpy(&af_w, &af_wc_P0.v.f_S20.f_L19, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=P0/S21/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 4); memcpy(&af_w, &af_wc_P1.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=P1/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 2); memcpy(&af_w, &af_wc_P2.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=P2/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L24, 8); memcpy(&af_w, &af_wc_P3.v.f_L24, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=P3/S28/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S26.f_L25, 4); memcpy(&af_w, &af_wc_P3.v.f_S26.f_L25, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P3/S28/S26/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L27, 8); memcpy(&af_w, &af_wc_P3.v.f_L27, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P3/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_L29, 8); memcpy(&af_w, &af_wc_P4.v.f_S35.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P4/S42/S35/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_L30, 8); memcpy(&af_w, &af_wc_P4.v.f_S35.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=P4/S42/S35/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_S34.f_A32[0], 4); memcpy(&af_w, &af_wc_P4.v.f_S35.f_S34.f_A32[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[0] path=P4/S42/S35/S34/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_S34.f_A32[1], 4); memcpy(&af_w, &af_wc_P4.v.f_S35.f_S34.f_A32[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[1] path=P4/S42/S35/S34/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_S34.f_L33, 8); memcpy(&af_w, &af_wc_P4.v.f_S35.f_S34.f_L33, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P4/S42/S35/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S38.f_A37[0], 1); memcpy(&af_w, &af_wc_P4.v.f_S38.f_A37[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=P4/S42/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S38.f_A37[1], 1); memcpy(&af_w, &af_wc_P4.v.f_S38.f_A37[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[1] path=P4/S42/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S38.f_A37[2], 1); memcpy(&af_w, &af_wc_P4.v.f_S38.f_A37[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[2] path=P4/S42/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A40[0], 1); memcpy(&af_w, &af_wc_P4.v.f_A40[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39[0] path=P4/S42/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L41, 8); memcpy(&af_w, &af_wc_P4.v.f_L41, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=P4/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 2); memcpy(&af_w, &af_wc_P5.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=P5/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 1); memcpy(&af_w, &af_wc_P6.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=P6/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 8); memcpy(&af_w, &af_wc_P7.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=P7/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 4); memcpy(&af_w, &af_wc_P8.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46 path=P8/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 2); memcpy(&af_w, &af_wc_P9.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=P9/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L48, 8); memcpy(&af_w, &af_wc_P10.v.f_L48, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=P10/S58/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L49, 4); memcpy(&af_w, &af_wc_P10.v.f_L49, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=P10/S58/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L50, 4); memcpy(&af_w, &af_wc_P10.v.f_L50, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=P10/S58/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L51, 8); memcpy(&af_w, &af_wc_P10.v.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=P10/S58/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[0].f_L52, 8); memcpy(&af_w, &af_wc_P10.v.f_A57[0].f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0] path=P10/S58/A57[0]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[0].f_A54[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A57[0].f_A54[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[0][0] path=P10/S58/A57[0]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[0].f_L55, 4); memcpy(&af_w, &af_wc_P10.v.f_A57[0].f_L55, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[0] path=P10/S58/A57[0]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[1].f_L52, 8); memcpy(&af_w, &af_wc_P10.v.f_A57[1].f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[1] path=P10/S58/A57[1]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[1].f_A54[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A57[1].f_A54[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[1][0] path=P10/S58/A57[1]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[1].f_L55, 4); memcpy(&af_w, &af_wc_P10.v.f_A57[1].f_L55, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[1] path=P10/S58/A57[1]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[2].f_L52, 8); memcpy(&af_w, &af_wc_P10.v.f_A57[2].f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[2] path=P10/S58/A57[2]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[2].f_A54[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A57[2].f_A54[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[2][0] path=P10/S58/A57[2]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[2].f_L55, 4); memcpy(&af_w, &af_wc_P10.v.f_A57[2].f_L55, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[2] path=P10/S58/A57[2]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[3].f_L52, 8); memcpy(&af_w, &af_wc_P10.v.f_A57[3].f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[3] path=P10/S58/A57[3]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[3].f_A54[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A57[3].f_A54[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[3][0] path=P10/S58/A57[3]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[3].f_L55, 4); memcpy(&af_w, &af_wc_P10.v.f_A57[3].f_L55, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[3] path=P10/S58/A57[3]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A4[0].f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0[0] path=preserve:P0/S21/A4[0]/S3/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A4[0].f_A2[0], 2); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_A2[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][0] path=preserve:P0/S21/A4[0]/S3/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A4[0].f_A2[1], 2); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_A2[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][1] path=preserve:P0/S21/A4[0]/S3/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A4[0].f_A2[2], 2); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_A2[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][2] path=preserve:P0/S21/A4[0]/S3/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A4[0].f_A2[3], 2); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_A2[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][3] path=preserve:P0/S21/A4[0]/S3/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A6[0], 8); memcpy(&af_w, &af_wp_P0.v.f_A6[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P0/S21/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A6[1], 8); memcpy(&af_w, &af_wp_P0.v.f_A6[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=preserve:P0/S21/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A6[2], 8); memcpy(&af_w, &af_wp_P0.v.f_A6[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2] path=preserve:P0/S21/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A6[3], 8); memcpy(&af_w, &af_wp_P0.v.f_A6[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[3] path=preserve:P0/S21/A6[3]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L7, 8); memcpy(&af_w, &af_wp_P0.v.f_L7, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P0/S21/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L8, 8); memcpy(&af_w, &af_wp_P0.v.f_L8, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P0/S21/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_S14.f_L9, 8); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_L9, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=preserve:P0/S21/S20/S14/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_S14.f_L10, 4); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_L10, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=preserve:P0/S21/S20/S14/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_S14.f_A12[0], 2); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_A12[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=preserve:P0/S21/S20/S14/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_S14.f_A12[1], 2); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_A12[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=preserve:P0/S21/S20/S14/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_S14.f_A12[2], 2); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_A12[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[2] path=preserve:P0/S21/S20/S14/A12[2]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_S14.f_L13, 2); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_L13, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P0/S21/S20/S14/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_L15, 4); memcpy(&af_w, &af_wp_P0.v.f_S20.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=preserve:P0/S21/S20/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_A17[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S20.f_A17[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[0] path=preserve:P0/S21/S20/A17[0]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_A17[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S20.f_A17[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[1] path=preserve:P0/S21/S20/A17[1]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_A17[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S20.f_A17[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[2] path=preserve:P0/S21/S20/A17[2]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_L18, 4); memcpy(&af_w, &af_wp_P0.v.f_S20.f_L18, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=preserve:P0/S21/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S20.f_L19, 4); memcpy(&af_w, &af_wp_P0.v.f_S20.f_L19, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=preserve:P0/S21/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 4); memcpy(&af_w, &af_wp_P1.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=preserve:P1/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 2); memcpy(&af_w, &af_wp_P2.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=preserve:P2/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L24, 8); memcpy(&af_w, &af_wp_P3.v.f_L24, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=preserve:P3/S28/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S26.f_L25, 4); memcpy(&af_w, &af_wp_P3.v.f_S26.f_L25, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P3/S28/S26/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L27, 8); memcpy(&af_w, &af_wp_P3.v.f_L27, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P3/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S35.f_L29, 8); memcpy(&af_w, &af_wp_P4.v.f_S35.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P4/S42/S35/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S35.f_L30, 8); memcpy(&af_w, &af_wp_P4.v.f_S35.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=preserve:P4/S42/S35/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S35.f_S34.f_A32[0], 4); memcpy(&af_w, &af_wp_P4.v.f_S35.f_S34.f_A32[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[0] path=preserve:P4/S42/S35/S34/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S35.f_S34.f_A32[1], 4); memcpy(&af_w, &af_wp_P4.v.f_S35.f_S34.f_A32[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[1] path=preserve:P4/S42/S35/S34/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S35.f_S34.f_L33, 8); memcpy(&af_w, &af_wp_P4.v.f_S35.f_S34.f_L33, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P4/S42/S35/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S38.f_A37[0], 1); memcpy(&af_w, &af_wp_P4.v.f_S38.f_A37[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=preserve:P4/S42/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S38.f_A37[1], 1); memcpy(&af_w, &af_wp_P4.v.f_S38.f_A37[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[1] path=preserve:P4/S42/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S38.f_A37[2], 1); memcpy(&af_w, &af_wp_P4.v.f_S38.f_A37[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[2] path=preserve:P4/S42/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A40[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A40[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39[0] path=preserve:P4/S42/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L41, 8); memcpy(&af_w, &af_wp_P4.v.f_L41, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=preserve:P4/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v, 2); memcpy(&af_w, &af_wp_P5.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=preserve:P5/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v, 1); memcpy(&af_w, &af_wp_P6.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=preserve:P6/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 8); memcpy(&af_w, &af_wp_P7.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=preserve:P7/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v, 4); memcpy(&af_w, &af_wp_P8.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46 path=preserve:P8/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v, 2); memcpy(&af_w, &af_wp_P9.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=preserve:P9/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L48, 8); memcpy(&af_w, &af_wp_P10.v.f_L48, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=preserve:P10/S58/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L49, 4); memcpy(&af_w, &af_wp_P10.v.f_L49, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=preserve:P10/S58/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L50, 4); memcpy(&af_w, &af_wp_P10.v.f_L50, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=preserve:P10/S58/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L51, 8); memcpy(&af_w, &af_wp_P10.v.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=preserve:P10/S58/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[0].f_L52, 8); memcpy(&af_w, &af_wp_P10.v.f_A57[0].f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0] path=preserve:P10/S58/A57[0]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[0].f_A54[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A57[0].f_A54[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[0][0] path=preserve:P10/S58/A57[0]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[0].f_L55, 4); memcpy(&af_w, &af_wp_P10.v.f_A57[0].f_L55, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[0] path=preserve:P10/S58/A57[0]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[1].f_L52, 8); memcpy(&af_w, &af_wp_P10.v.f_A57[1].f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[1] path=preserve:P10/S58/A57[1]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[1].f_A54[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A57[1].f_A54[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[1][0] path=preserve:P10/S58/A57[1]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[1].f_L55, 4); memcpy(&af_w, &af_wp_P10.v.f_A57[1].f_L55, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[1] path=preserve:P10/S58/A57[1]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[2].f_L52, 8); memcpy(&af_w, &af_wp_P10.v.f_A57[2].f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[2] path=preserve:P10/S58/A57[2]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[2].f_A54[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A57[2].f_A54[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[2][0] path=preserve:P10/S58/A57[2]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[2].f_L55, 4); memcpy(&af_w, &af_wp_P10.v.f_A57[2].f_L55, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[2] path=preserve:P10/S58/A57[2]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[3].f_L52, 8); memcpy(&af_w, &af_wp_P10.v.f_A57[3].f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[3] path=preserve:P10/S58/A57[3]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[3].f_A54[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A57[3].f_A54[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[3][0] path=preserve:P10/S58/A57[3]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A57[3].f_L55, 4); memcpy(&af_w, &af_wp_P10.v.f_A57[3].f_L55, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[3] path=preserve:P10/S58/A57[3]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L59, 1); memcpy(&af_w, &af_exp.f_L59, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L59 path=RET/S65/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L60, 4); memcpy(&af_w, &af_exp.f_L60, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L60 path=RET/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L61, 1); memcpy(&af_w, &af_exp.f_L61, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L61 path=RET/S65/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S64.f_L62, 2); memcpy(&af_w, &af_exp.f_S64.f_L62, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L62 path=RET/S65/S64/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S64.f_L63, 4); memcpy(&af_w, &af_exp.f_S64.f_L63, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L63 path=RET/S65/S64/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_L0, 4); memcpy(&af_w, &af_wl_P0.v.f_A4[0].f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0[0] path=P0/S21/A4[0]/S3/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_A2[0], 2); memcpy(&af_w, &af_wl_P0.v.f_A4[0].f_A2[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][0] path=P0/S21/A4[0]/S3/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_A2[1], 2); memcpy(&af_w, &af_wl_P0.v.f_A4[0].f_A2[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][1] path=P0/S21/A4[0]/S3/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_A2[2], 2); memcpy(&af_w, &af_wl_P0.v.f_A4[0].f_A2[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][2] path=P0/S21/A4[0]/S3/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A4[0].f_A2[3], 2); memcpy(&af_w, &af_wl_P0.v.f_A4[0].f_A2[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][3] path=P0/S21/A4[0]/S3/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[0], 8); memcpy(&af_w, &af_wl_P0.v.f_A6[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P0/S21/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[1], 8); memcpy(&af_w, &af_wl_P0.v.f_A6[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=P0/S21/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[2], 8); memcpy(&af_w, &af_wl_P0.v.f_A6[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2] path=P0/S21/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[3], 8); memcpy(&af_w, &af_wl_P0.v.f_A6[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[3] path=P0/S21/A6[3]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L7, 8); memcpy(&af_w, &af_wl_P0.v.f_L7, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P0/S21/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L8, 8); memcpy(&af_w, &af_wl_P0.v.f_L8, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P0/S21/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_L9, 8); memcpy(&af_w, &af_wl_P0.v.f_S20.f_S14.f_L9, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=P0/S21/S20/S14/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_L10, 4); memcpy(&af_w, &af_wl_P0.v.f_S20.f_S14.f_L10, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=P0/S21/S20/S14/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_A12[0], 2); memcpy(&af_w, &af_wl_P0.v.f_S20.f_S14.f_A12[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=P0/S21/S20/S14/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_A12[1], 2); memcpy(&af_w, &af_wl_P0.v.f_S20.f_S14.f_A12[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=P0/S21/S20/S14/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_A12[2], 2); memcpy(&af_w, &af_wl_P0.v.f_S20.f_S14.f_A12[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[2] path=P0/S21/S20/S14/A12[2]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_S14.f_L13, 2); memcpy(&af_w, &af_wl_P0.v.f_S20.f_S14.f_L13, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P0/S21/S20/S14/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_L15, 4); memcpy(&af_w, &af_wl_P0.v.f_S20.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=P0/S21/S20/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_A17[0], 8); memcpy(&af_w, &af_wl_P0.v.f_S20.f_A17[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[0] path=P0/S21/S20/A17[0]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_A17[1], 8); memcpy(&af_w, &af_wl_P0.v.f_S20.f_A17[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[1] path=P0/S21/S20/A17[1]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_A17[2], 8); memcpy(&af_w, &af_wl_P0.v.f_S20.f_A17[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[2] path=P0/S21/S20/A17[2]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_L18, 4); memcpy(&af_w, &af_wl_P0.v.f_S20.f_L18, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=P0/S21/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S20.f_L19, 4); memcpy(&af_w, &af_wl_P0.v.f_S20.f_L19, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=P0/S21/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 4); memcpy(&af_w, &af_wl_P1.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=P1/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 2); memcpy(&af_w, &af_wl_P2.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=P2/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L24, 8); memcpy(&af_w, &af_wl_P3.v.f_L24, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=P3/S28/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S26.f_L25, 4); memcpy(&af_w, &af_wl_P3.v.f_S26.f_L25, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P3/S28/S26/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L27, 8); memcpy(&af_w, &af_wl_P3.v.f_L27, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P3/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_L29, 8); memcpy(&af_w, &af_wl_P4.v.f_S35.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P4/S42/S35/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_L30, 8); memcpy(&af_w, &af_wl_P4.v.f_S35.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=P4/S42/S35/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_S34.f_A32[0], 4); memcpy(&af_w, &af_wl_P4.v.f_S35.f_S34.f_A32[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[0] path=P4/S42/S35/S34/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_S34.f_A32[1], 4); memcpy(&af_w, &af_wl_P4.v.f_S35.f_S34.f_A32[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[1] path=P4/S42/S35/S34/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S35.f_S34.f_L33, 8); memcpy(&af_w, &af_wl_P4.v.f_S35.f_S34.f_L33, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P4/S42/S35/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S38.f_A37[0], 1); memcpy(&af_w, &af_wl_P4.v.f_S38.f_A37[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=P4/S42/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S38.f_A37[1], 1); memcpy(&af_w, &af_wl_P4.v.f_S38.f_A37[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[1] path=P4/S42/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S38.f_A37[2], 1); memcpy(&af_w, &af_wl_P4.v.f_S38.f_A37[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[2] path=P4/S42/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A40[0], 1); memcpy(&af_w, &af_wl_P4.v.f_A40[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39[0] path=P4/S42/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L41, 8); memcpy(&af_w, &af_wl_P4.v.f_L41, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=P4/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 2); memcpy(&af_w, &af_wl_P5.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=P5/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 1); memcpy(&af_w, &af_wl_P6.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=P6/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 8); memcpy(&af_w, &af_wl_P7.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=P7/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 4); memcpy(&af_w, &af_wl_P8.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46 path=P8/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 2); memcpy(&af_w, &af_wl_P9.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=P9/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L48, 8); memcpy(&af_w, &af_wl_P10.v.f_L48, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=P10/S58/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L49, 4); memcpy(&af_w, &af_wl_P10.v.f_L49, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=P10/S58/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L50, 4); memcpy(&af_w, &af_wl_P10.v.f_L50, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=P10/S58/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L51, 8); memcpy(&af_w, &af_wl_P10.v.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=P10/S58/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[0].f_L52, 8); memcpy(&af_w, &af_wl_P10.v.f_A57[0].f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0] path=P10/S58/A57[0]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[0].f_A54[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A57[0].f_A54[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[0][0] path=P10/S58/A57[0]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[0].f_L55, 4); memcpy(&af_w, &af_wl_P10.v.f_A57[0].f_L55, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[0] path=P10/S58/A57[0]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[1].f_L52, 8); memcpy(&af_w, &af_wl_P10.v.f_A57[1].f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[1] path=P10/S58/A57[1]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[1].f_A54[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A57[1].f_A54[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[1][0] path=P10/S58/A57[1]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[1].f_L55, 4); memcpy(&af_w, &af_wl_P10.v.f_A57[1].f_L55, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[1] path=P10/S58/A57[1]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[2].f_L52, 8); memcpy(&af_w, &af_wl_P10.v.f_A57[2].f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[2] path=P10/S58/A57[2]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[2].f_A54[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A57[2].f_A54[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[2][0] path=P10/S58/A57[2]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[2].f_L55, 4); memcpy(&af_w, &af_wl_P10.v.f_A57[2].f_L55, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[2] path=P10/S58/A57[2]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[3].f_L52, 8); memcpy(&af_w, &af_wl_P10.v.f_A57[3].f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[3] path=P10/S58/A57[3]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[3].f_A54[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A57[3].f_A54[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[3][0] path=P10/S58/A57[3]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A57[3].f_L55, 4); memcpy(&af_w, &af_wl_P10.v.f_A57[3].f_L55, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[3] path=P10/S58/A57[3]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A4[0].f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0[0] path=preserve-closure:P0/S21/A4[0]/S3/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A4[0].f_A2[0], 2); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_A2[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][0] path=preserve-closure:P0/S21/A4[0]/S3/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A4[0].f_A2[1], 2); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_A2[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][1] path=preserve-closure:P0/S21/A4[0]/S3/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A4[0].f_A2[2], 2); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_A2[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][2] path=preserve-closure:P0/S21/A4[0]/S3/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A4[0].f_A2[3], 2); memcpy(&af_w, &af_wp_P0.v.f_A4[0].f_A2[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][3] path=preserve-closure:P0/S21/A4[0]/S3/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A6[0], 8); memcpy(&af_w, &af_wp_P0.v.f_A6[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P0/S21/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A6[1], 8); memcpy(&af_w, &af_wp_P0.v.f_A6[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=preserve-closure:P0/S21/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A6[2], 8); memcpy(&af_w, &af_wp_P0.v.f_A6[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2] path=preserve-closure:P0/S21/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A6[3], 8); memcpy(&af_w, &af_wp_P0.v.f_A6[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[3] path=preserve-closure:P0/S21/A6[3]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L7, 8); memcpy(&af_w, &af_wp_P0.v.f_L7, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P0/S21/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L8, 8); memcpy(&af_w, &af_wp_P0.v.f_L8, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P0/S21/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_S14.f_L9, 8); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_L9, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=preserve-closure:P0/S21/S20/S14/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_S14.f_L10, 4); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_L10, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=preserve-closure:P0/S21/S20/S14/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_S14.f_A12[0], 2); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_A12[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=preserve-closure:P0/S21/S20/S14/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_S14.f_A12[1], 2); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_A12[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=preserve-closure:P0/S21/S20/S14/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_S14.f_A12[2], 2); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_A12[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[2] path=preserve-closure:P0/S21/S20/S14/A12[2]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_S14.f_L13, 2); memcpy(&af_w, &af_wp_P0.v.f_S20.f_S14.f_L13, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P0/S21/S20/S14/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_L15, 4); memcpy(&af_w, &af_wp_P0.v.f_S20.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=preserve-closure:P0/S21/S20/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_A17[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S20.f_A17[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[0] path=preserve-closure:P0/S21/S20/A17[0]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_A17[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S20.f_A17[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[1] path=preserve-closure:P0/S21/S20/A17[1]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_A17[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S20.f_A17[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[2] path=preserve-closure:P0/S21/S20/A17[2]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_L18, 4); memcpy(&af_w, &af_wp_P0.v.f_S20.f_L18, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=preserve-closure:P0/S21/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S20.f_L19, 4); memcpy(&af_w, &af_wp_P0.v.f_S20.f_L19, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=preserve-closure:P0/S21/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 4); memcpy(&af_w, &af_wp_P1.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=preserve-closure:P1/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 2); memcpy(&af_w, &af_wp_P2.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=preserve-closure:P2/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L24, 8); memcpy(&af_w, &af_wp_P3.v.f_L24, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=preserve-closure:P3/S28/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S26.f_L25, 4); memcpy(&af_w, &af_wp_P3.v.f_S26.f_L25, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P3/S28/S26/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L27, 8); memcpy(&af_w, &af_wp_P3.v.f_L27, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P3/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S35.f_L29, 8); memcpy(&af_w, &af_wp_P4.v.f_S35.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P4/S42/S35/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S35.f_L30, 8); memcpy(&af_w, &af_wp_P4.v.f_S35.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=preserve-closure:P4/S42/S35/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S35.f_S34.f_A32[0], 4); memcpy(&af_w, &af_wp_P4.v.f_S35.f_S34.f_A32[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[0] path=preserve-closure:P4/S42/S35/S34/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S35.f_S34.f_A32[1], 4); memcpy(&af_w, &af_wp_P4.v.f_S35.f_S34.f_A32[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[1] path=preserve-closure:P4/S42/S35/S34/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S35.f_S34.f_L33, 8); memcpy(&af_w, &af_wp_P4.v.f_S35.f_S34.f_L33, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P4/S42/S35/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S38.f_A37[0], 1); memcpy(&af_w, &af_wp_P4.v.f_S38.f_A37[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=preserve-closure:P4/S42/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S38.f_A37[1], 1); memcpy(&af_w, &af_wp_P4.v.f_S38.f_A37[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[1] path=preserve-closure:P4/S42/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S38.f_A37[2], 1); memcpy(&af_w, &af_wp_P4.v.f_S38.f_A37[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[2] path=preserve-closure:P4/S42/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A40[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A40[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39[0] path=preserve-closure:P4/S42/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L41, 8); memcpy(&af_w, &af_wp_P4.v.f_L41, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=preserve-closure:P4/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v, 2); memcpy(&af_w, &af_wp_P5.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=preserve-closure:P5/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v, 1); memcpy(&af_w, &af_wp_P6.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=preserve-closure:P6/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 8); memcpy(&af_w, &af_wp_P7.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=preserve-closure:P7/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v, 4); memcpy(&af_w, &af_wp_P8.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46 path=preserve-closure:P8/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v, 2); memcpy(&af_w, &af_wp_P9.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=preserve-closure:P9/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L48, 8); memcpy(&af_w, &af_wp_P10.v.f_L48, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=preserve-closure:P10/S58/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L49, 4); memcpy(&af_w, &af_wp_P10.v.f_L49, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=preserve-closure:P10/S58/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L50, 4); memcpy(&af_w, &af_wp_P10.v.f_L50, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=preserve-closure:P10/S58/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L51, 8); memcpy(&af_w, &af_wp_P10.v.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=preserve-closure:P10/S58/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[0].f_L52, 8); memcpy(&af_w, &af_wp_P10.v.f_A57[0].f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0] path=preserve-closure:P10/S58/A57[0]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[0].f_A54[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A57[0].f_A54[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[0][0] path=preserve-closure:P10/S58/A57[0]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[0].f_L55, 4); memcpy(&af_w, &af_wp_P10.v.f_A57[0].f_L55, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[0] path=preserve-closure:P10/S58/A57[0]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[1].f_L52, 8); memcpy(&af_w, &af_wp_P10.v.f_A57[1].f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[1] path=preserve-closure:P10/S58/A57[1]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[1].f_A54[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A57[1].f_A54[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[1][0] path=preserve-closure:P10/S58/A57[1]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[1].f_L55, 4); memcpy(&af_w, &af_wp_P10.v.f_A57[1].f_L55, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[1] path=preserve-closure:P10/S58/A57[1]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[2].f_L52, 8); memcpy(&af_w, &af_wp_P10.v.f_A57[2].f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[2] path=preserve-closure:P10/S58/A57[2]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[2].f_A54[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A57[2].f_A54[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[2][0] path=preserve-closure:P10/S58/A57[2]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[2].f_L55, 4); memcpy(&af_w, &af_wp_P10.v.f_A57[2].f_L55, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[2] path=preserve-closure:P10/S58/A57[2]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[3].f_L52, 8); memcpy(&af_w, &af_wp_P10.v.f_A57[3].f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[3] path=preserve-closure:P10/S58/A57[3]/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[3].f_A54[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A57[3].f_A54[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[3][0] path=preserve-closure:P10/S58/A57[3]/S56/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A57[3].f_L55, 4); memcpy(&af_w, &af_wp_P10.v.f_A57[3].f_L55, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[3] path=preserve-closure:P10/S58/A57[3]/S56/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L59, 1); memcpy(&af_w, &af_exp.f_L59, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L59 path=RET/S65/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L60, 4); memcpy(&af_w, &af_exp.f_L60, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L60 path=RET/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L61, 1); memcpy(&af_w, &af_exp.f_L61, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L61 path=RET/S65/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_S64.f_L62, 2); memcpy(&af_w, &af_exp.f_S64.f_L62, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L62 path=RET/S65/S64/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_S64.f_L63, 4); memcpy(&af_w, &af_exp.f_S64.f_L63, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L63 path=RET/S65/S64/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L59, 1); memcpy(&af_w, &af_rc_cl.v.f_L59, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L59 path=cross:RET/S65/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L60, 4); memcpy(&af_w, &af_rc_cl.v.f_L60, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L60 path=cross:RET/S65/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L61, 1); memcpy(&af_w, &af_rc_cl.v.f_L61, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L61 path=cross:RET/S65/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S64.f_L62, 2); memcpy(&af_w, &af_rc_cl.v.f_S64.f_L62, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L62 path=cross:RET/S65/S64/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S64.f_L63, 4); memcpy(&af_w, &af_rc_cl.v.f_S64.f_L63, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L63 path=cross:RET/S65/S64/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
