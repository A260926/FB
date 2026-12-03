/* AUTO-GENERATED two-direction oracle worker for case r999001-012. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9);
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
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S13 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S13_el };

static ffi_type *af_ffi_S14_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    &af_ffi_S13,
    NULL
};
static ffi_type af_ffi_S14 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S14_el };

static ffi_type *af_ffi_S21_el[] = {
    &ffi_type_float,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S21 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S21_el };

static ffi_type *af_ffi_S24_el[] = {
    &ffi_type_uint64,
    &af_ffi_S14,
    &ffi_type_sint32,
    &af_ffi_S21,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S24 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S24_el };

static ffi_type *af_ffi_S34_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S34 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S34_el };

static ffi_type *af_ffi_S38_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &af_ffi_S34,
    &ffi_type_uint16,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S38 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S38_el };

static ffi_type *af_ffi_S40_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S40 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S40_el };

static ffi_type *af_ffi_S42_el[] = {
    &af_ffi_S38,
    &af_ffi_S40,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S42 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S42_el };

static ffi_type *af_ffi_S51_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint8,
    &ffi_type_sint32,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S51 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S51_el };

static ffi_type *af_ffi_S53_el[] = {
    &af_ffi_S51,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S53 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S53_el };

static ffi_type *af_ffi_S64_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_sint32,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S64 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S64_el };

static ffi_type *af_ffi_S65_el[] = {
    &ffi_type_float,
    &af_ffi_S64,
    NULL
};
static ffi_type af_ffi_S65 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S65_el };

static ffi_type *af_ffi_S66_el[] = {
    &ffi_type_sint8,
    &ffi_type_uint16,
    &af_ffi_S53,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &af_ffi_S65,
    NULL
};
static ffi_type af_ffi_S66 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S66_el };

static ffi_type *af_ffi_S70_el[] = {
    &ffi_type_sint32,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S70 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S70_el };

static void af_emit_ffi_layout(void) {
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S66, af_off);
        printf("FL S66 %zu %u\n", (size_t)af_ffi_S66.size, (unsigned)af_ffi_S66.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S66.elements[af_i] != NULL) {
                printf("FO S66 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S66 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9) {
    af_R_t af_r;
    af_r = (double)((p_P1) + (2));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L4, &af_b, 8); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_S14.f_L5, &af_b, 4); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S14.f_A7[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S14.f_A7[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S14.f_A7[2], &af_b, 1); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S14.f_A9[0], &af_b, 2); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_S14.f_S13.f_L10, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S14.f_S13.f_A12[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_S14.f_S13.f_A12[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L15, &af_b, 4); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_S21.f_L16, &af_b, 4); }
    { uint64_t af_b = 0x3fc0000000000000ULL; memcpy(&(*dst).f_S21.f_A18[0], &af_b, 8); }
    { uint64_t af_b = 0xbff0000000000000ULL; memcpy(&(*dst).f_S21.f_A18[1], &af_b, 8); }
    { uint64_t af_b = 0x4090000000000000ULL; memcpy(&(*dst).f_S21.f_A18[2], &af_b, 8); }
    { uint64_t af_b = 0xc000000000000000ULL; memcpy(&(*dst).f_S21.f_A18[3], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S21.f_A20[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S21.f_A20[1], &af_b, 8); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A23[0], &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_S38.f_A27[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000042c80000ULL; memcpy(&(*dst).f_S38.f_A27[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000042800000ULL; memcpy(&(*dst).f_S38.f_A27[2], &af_b, 4); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S38.f_A29[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S38.f_A29[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S38.f_A29[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S38.f_A29[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S38.f_S34.f_A31[0], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S38.f_S34.f_A31[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_S38.f_S34.f_A31[2], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S38.f_S34.f_A31[3], &af_b, 2); }
    { uint64_t af_b = 0x00000000c0000000ULL; memcpy(&(*dst).f_S38.f_S34.f_A33[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_S38.f_S34.f_A33[1], &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_S38.f_S34.f_A33[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_S38.f_S34.f_A33[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S38.f_L35, &af_b, 2); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_S38.f_A37[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_S38.f_A37[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_S38.f_A37[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S38.f_A37[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S40.f_L39, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L41, &af_b, 8); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_L43, &af_b, 1); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_L44, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S53.f_S51.f_A46[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S53.f_S51.f_A46[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S53.f_S51.f_A46[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_S53.f_S51.f_A46[3], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S53.f_S51.f_L47, &af_b, 1); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S53.f_S51.f_L48, &af_b, 4); }
    { uint64_t af_b = 0x4050000000000000ULL; memcpy(&(*dst).f_S53.f_S51.f_A50[0], &af_b, 8); }
    { uint64_t af_b = 0x4030000000000000ULL; memcpy(&(*dst).f_S53.f_S51.f_A50[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S53.f_L52, &af_b, 8); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A55[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A55[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A55[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A55[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_S65.f_L56, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S65.f_S64.f_A58[0], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S65.f_S64.f_A58[1], &af_b, 2); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S65.f_S64.f_A60[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S65.f_S64.f_A60[1], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S65.f_S64.f_A60[2], &af_b, 8); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S65.f_S64.f_L61, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S65.f_S64.f_A63[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S65.f_S64.f_A63[1], &af_b, 8); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_L68, &af_b, 4); }
    { uint64_t af_b = 0x0000000041420000ULL; memcpy(&(*dst).f_L69, &af_b, 4); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9);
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
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4, l_P5, l_P6, l_P7, l_P8, l_P9);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r999001-012\n");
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
    af_rs_call.g0 = af_guard_magic("ret:call:g0"); af_rs_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &ffi_type_uint16;
    af_argtypes[1] = &ffi_type_uint16;
    af_argtypes[2] = &ffi_type_sint32;
    af_argtypes[3] = &ffi_type_uint16;
    af_argtypes[4] = &af_ffi_S24;
    af_argtypes[5] = &ffi_type_sint32;
    af_argtypes[6] = &af_ffi_S42;
    af_argtypes[7] = &af_ffi_S66;
    af_argtypes[8] = &ffi_type_uint64;
    af_argtypes[9] = &af_ffi_S70;
    af_argtypes[10] = NULL;
    ffi_type *af_rtype = &ffi_type_double;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 10, af_rtype, af_argtypes);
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
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir, 8); memcpy(&af_w, &af_exp, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L71 path=RET/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    af_check_guard(af_rs_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rs_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 2); memcpy(&af_w, &af_wc_P0.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 2); memcpy(&af_w, &af_wc_P1.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 4); memcpy(&af_w, &af_wc_P2.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P2/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 2); memcpy(&af_w, &af_wc_P3.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P3/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L4, 8); memcpy(&af_w, &af_wc_P4.v.f_L4, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P4/S24/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_L5, 4); memcpy(&af_w, &af_wc_P4.v.f_S14.f_L5, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P4/S24/S14/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_A7[0], 1); memcpy(&af_w, &af_wc_P4.v.f_S14.f_A7[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=P4/S24/S14/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_A7[1], 1); memcpy(&af_w, &af_wc_P4.v.f_S14.f_A7[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=P4/S24/S14/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_A7[2], 1); memcpy(&af_w, &af_wc_P4.v.f_S14.f_A7[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[2] path=P4/S24/S14/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_A9[0], 2); memcpy(&af_w, &af_wc_P4.v.f_S14.f_A9[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0] path=P4/S24/S14/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_S13.f_L10, 8); memcpy(&af_w, &af_wc_P4.v.f_S14.f_S13.f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=P4/S24/S14/S13/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_S13.f_A12[0], 8); memcpy(&af_w, &af_wc_P4.v.f_S14.f_S13.f_A12[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=P4/S24/S14/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_S13.f_A12[1], 8); memcpy(&af_w, &af_wc_P4.v.f_S14.f_S13.f_A12[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=P4/S24/S14/S13/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L15, 4); memcpy(&af_w, &af_wc_P4.v.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=P4/S24/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_L16, 4); memcpy(&af_w, &af_wc_P4.v.f_S21.f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P4/S24/S21/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A18[0], 8); memcpy(&af_w, &af_wc_P4.v.f_S21.f_A18[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0] path=P4/S24/S21/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A18[1], 8); memcpy(&af_w, &af_wc_P4.v.f_S21.f_A18[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[1] path=P4/S24/S21/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A18[2], 8); memcpy(&af_w, &af_wc_P4.v.f_S21.f_A18[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[2] path=P4/S24/S21/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A18[3], 8); memcpy(&af_w, &af_wc_P4.v.f_S21.f_A18[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[3] path=P4/S24/S21/A18[3]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A20[0], 8); memcpy(&af_w, &af_wc_P4.v.f_S21.f_A20[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=P4/S24/S21/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A20[1], 8); memcpy(&af_w, &af_wc_P4.v.f_S21.f_A20[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=P4/S24/S21/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A23[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A23[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=P4/S24/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 4); memcpy(&af_w, &af_wc_P5.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P5/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A27[0], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A27[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=P6/S42/S38/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A27[1], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A27[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[1] path=P6/S42/S38/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A27[2], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A27[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[2] path=P6/S42/S38/A27[2]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A29[0], 1); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A29[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=P6/S42/S38/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A29[1], 1); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A29[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=P6/S42/S38/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A29[2], 1); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A29[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=P6/S42/S38/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A29[3], 1); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A29[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[3] path=P6/S42/S38/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A31[0], 2); memcpy(&af_w, &af_wc_P6.v.f_S38.f_S34.f_A31[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0] path=P6/S42/S38/S34/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A31[1], 2); memcpy(&af_w, &af_wc_P6.v.f_S38.f_S34.f_A31[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[1] path=P6/S42/S38/S34/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A31[2], 2); memcpy(&af_w, &af_wc_P6.v.f_S38.f_S34.f_A31[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[2] path=P6/S42/S38/S34/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A31[3], 2); memcpy(&af_w, &af_wc_P6.v.f_S38.f_S34.f_A31[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[3] path=P6/S42/S38/S34/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A33[0], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_S34.f_A33[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0] path=P6/S42/S38/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A33[1], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_S34.f_A33[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[1] path=P6/S42/S38/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A33[2], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_S34.f_A33[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[2] path=P6/S42/S38/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A33[3], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_S34.f_A33[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[3] path=P6/S42/S38/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_L35, 2); memcpy(&af_w, &af_wc_P6.v.f_S38.f_L35, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P6/S42/S38/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A37[0], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A37[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=P6/S42/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A37[1], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A37[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[1] path=P6/S42/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A37[2], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A37[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[2] path=P6/S42/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A37[3], 4); memcpy(&af_w, &af_wc_P6.v.f_S38.f_A37[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[3] path=P6/S42/S38/A37[3]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S40.f_L39, 4); memcpy(&af_w, &af_wc_P6.v.f_S40.f_L39, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=P6/S42/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L41, 8); memcpy(&af_w, &af_wc_P6.v.f_L41, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=P6/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L43, 1); memcpy(&af_w, &af_wc_P7.v.f_L43, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=P7/S66/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L44, 2); memcpy(&af_w, &af_wc_P7.v.f_L44, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=P7/S66/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A46[0], 2); memcpy(&af_w, &af_wc_P7.v.f_S53.f_S51.f_A46[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0] path=P7/S66/S53/S51/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A46[1], 2); memcpy(&af_w, &af_wc_P7.v.f_S53.f_S51.f_A46[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[1] path=P7/S66/S53/S51/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A46[2], 2); memcpy(&af_w, &af_wc_P7.v.f_S53.f_S51.f_A46[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[2] path=P7/S66/S53/S51/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A46[3], 2); memcpy(&af_w, &af_wc_P7.v.f_S53.f_S51.f_A46[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[3] path=P7/S66/S53/S51/A46[3]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_L47, 1); memcpy(&af_w, &af_wc_P7.v.f_S53.f_S51.f_L47, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=P7/S66/S53/S51/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_L48, 4); memcpy(&af_w, &af_wc_P7.v.f_S53.f_S51.f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=P7/S66/S53/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A50[0], 8); memcpy(&af_w, &af_wc_P7.v.f_S53.f_S51.f_A50[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[0] path=P7/S66/S53/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A50[1], 8); memcpy(&af_w, &af_wc_P7.v.f_S53.f_S51.f_A50[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[1] path=P7/S66/S53/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_L52, 8); memcpy(&af_w, &af_wc_P7.v.f_S53.f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=P7/S66/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[0], 1); memcpy(&af_w, &af_wc_P7.v.f_A55[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=P7/S66/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[1], 1); memcpy(&af_w, &af_wc_P7.v.f_A55[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[1] path=P7/S66/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[2], 1); memcpy(&af_w, &af_wc_P7.v.f_A55[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[2] path=P7/S66/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[3], 1); memcpy(&af_w, &af_wc_P7.v.f_A55[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[3] path=P7/S66/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_L56, 4); memcpy(&af_w, &af_wc_P7.v.f_S65.f_L56, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=P7/S66/S65/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A58[0], 2); memcpy(&af_w, &af_wc_P7.v.f_S65.f_S64.f_A58[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[0] path=P7/S66/S65/S64/A58[0]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A58[1], 2); memcpy(&af_w, &af_wc_P7.v.f_S65.f_S64.f_A58[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[1] path=P7/S66/S65/S64/A58[1]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A60[0], 8); memcpy(&af_w, &af_wc_P7.v.f_S65.f_S64.f_A60[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[0] path=P7/S66/S65/S64/A60[0]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A60[1], 8); memcpy(&af_w, &af_wc_P7.v.f_S65.f_S64.f_A60[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[1] path=P7/S66/S65/S64/A60[1]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A60[2], 8); memcpy(&af_w, &af_wc_P7.v.f_S65.f_S64.f_A60[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[2] path=P7/S66/S65/S64/A60[2]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_L61, 4); memcpy(&af_w, &af_wc_P7.v.f_S65.f_S64.f_L61, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=P7/S66/S65/S64/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A63[0], 8); memcpy(&af_w, &af_wc_P7.v.f_S65.f_S64.f_A63[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[0] path=P7/S66/S65/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A63[1], 8); memcpy(&af_w, &af_wc_P7.v.f_S65.f_S64.f_A63[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[1] path=P7/S66/S65/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 8); memcpy(&af_w, &af_wc_P8.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67 path=P8/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L68, 4); memcpy(&af_w, &af_wc_P9.v.f_L68, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L68 path=P9/S70/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L69, 4); memcpy(&af_w, &af_wc_P9.v.f_L69, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=P9/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 2); memcpy(&af_w, &af_wp_P0.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 2); memcpy(&af_w, &af_wp_P1.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 4); memcpy(&af_w, &af_wp_P2.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P2/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v, 2); memcpy(&af_w, &af_wp_P3.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P3/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L4, 8); memcpy(&af_w, &af_wp_P4.v.f_L4, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P4/S24/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S14.f_L5, 4); memcpy(&af_w, &af_wp_P4.v.f_S14.f_L5, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P4/S24/S14/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S14.f_A7[0], 1); memcpy(&af_w, &af_wp_P4.v.f_S14.f_A7[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=preserve:P4/S24/S14/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S14.f_A7[1], 1); memcpy(&af_w, &af_wp_P4.v.f_S14.f_A7[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=preserve:P4/S24/S14/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S14.f_A7[2], 1); memcpy(&af_w, &af_wp_P4.v.f_S14.f_A7[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[2] path=preserve:P4/S24/S14/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S14.f_A9[0], 2); memcpy(&af_w, &af_wp_P4.v.f_S14.f_A9[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0] path=preserve:P4/S24/S14/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S14.f_S13.f_L10, 8); memcpy(&af_w, &af_wp_P4.v.f_S14.f_S13.f_L10, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=preserve:P4/S24/S14/S13/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S14.f_S13.f_A12[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S14.f_S13.f_A12[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=preserve:P4/S24/S14/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S14.f_S13.f_A12[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S14.f_S13.f_A12[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=preserve:P4/S24/S14/S13/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L15, 4); memcpy(&af_w, &af_wp_P4.v.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=preserve:P4/S24/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S21.f_L16, 4); memcpy(&af_w, &af_wp_P4.v.f_S21.f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P4/S24/S21/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S21.f_A18[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A18[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0] path=preserve:P4/S24/S21/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S21.f_A18[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A18[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[1] path=preserve:P4/S24/S21/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S21.f_A18[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A18[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[2] path=preserve:P4/S24/S21/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S21.f_A18[3], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A18[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[3] path=preserve:P4/S24/S21/A18[3]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S21.f_A20[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A20[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=preserve:P4/S24/S21/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S21.f_A20[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A20[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=preserve:P4/S24/S21/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A23[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A23[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=preserve:P4/S24/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v, 4); memcpy(&af_w, &af_wp_P5.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P5/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A27[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A27[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=preserve:P6/S42/S38/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A27[1], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A27[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[1] path=preserve:P6/S42/S38/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A27[2], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A27[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[2] path=preserve:P6/S42/S38/A27[2]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A29[0], 1); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A29[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=preserve:P6/S42/S38/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A29[1], 1); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A29[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=preserve:P6/S42/S38/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A29[2], 1); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A29[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=preserve:P6/S42/S38/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A29[3], 1); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A29[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[3] path=preserve:P6/S42/S38/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_S34.f_A31[0], 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A31[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0] path=preserve:P6/S42/S38/S34/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_S34.f_A31[1], 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A31[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[1] path=preserve:P6/S42/S38/S34/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_S34.f_A31[2], 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A31[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[2] path=preserve:P6/S42/S38/S34/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_S34.f_A31[3], 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A31[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[3] path=preserve:P6/S42/S38/S34/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_S34.f_A33[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A33[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0] path=preserve:P6/S42/S38/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_S34.f_A33[1], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A33[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[1] path=preserve:P6/S42/S38/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_S34.f_A33[2], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A33[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[2] path=preserve:P6/S42/S38/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_S34.f_A33[3], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A33[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[3] path=preserve:P6/S42/S38/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_L35, 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_L35, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P6/S42/S38/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A37[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A37[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=preserve:P6/S42/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A37[1], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A37[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[1] path=preserve:P6/S42/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A37[2], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A37[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[2] path=preserve:P6/S42/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S38.f_A37[3], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A37[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[3] path=preserve:P6/S42/S38/A37[3]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S40.f_L39, 4); memcpy(&af_w, &af_wp_P6.v.f_S40.f_L39, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=preserve:P6/S42/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L41, 8); memcpy(&af_w, &af_wp_P6.v.f_L41, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=preserve:P6/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_L43, 1); memcpy(&af_w, &af_wp_P7.v.f_L43, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=preserve:P7/S66/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_L44, 2); memcpy(&af_w, &af_wp_P7.v.f_L44, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=preserve:P7/S66/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_S51.f_A46[0], 2); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A46[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0] path=preserve:P7/S66/S53/S51/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_S51.f_A46[1], 2); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A46[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[1] path=preserve:P7/S66/S53/S51/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_S51.f_A46[2], 2); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A46[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[2] path=preserve:P7/S66/S53/S51/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_S51.f_A46[3], 2); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A46[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[3] path=preserve:P7/S66/S53/S51/A46[3]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_S51.f_L47, 1); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_L47, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=preserve:P7/S66/S53/S51/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_S51.f_L48, 4); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=preserve:P7/S66/S53/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_S51.f_A50[0], 8); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A50[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[0] path=preserve:P7/S66/S53/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_S51.f_A50[1], 8); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A50[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[1] path=preserve:P7/S66/S53/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S53.f_L52, 8); memcpy(&af_w, &af_wp_P7.v.f_S53.f_L52, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=preserve:P7/S66/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A55[0], 1); memcpy(&af_w, &af_wp_P7.v.f_A55[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=preserve:P7/S66/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A55[1], 1); memcpy(&af_w, &af_wp_P7.v.f_A55[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[1] path=preserve:P7/S66/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A55[2], 1); memcpy(&af_w, &af_wp_P7.v.f_A55[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[2] path=preserve:P7/S66/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A55[3], 1); memcpy(&af_w, &af_wp_P7.v.f_A55[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[3] path=preserve:P7/S66/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_L56, 4); memcpy(&af_w, &af_wp_P7.v.f_S65.f_L56, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56 path=preserve:P7/S66/S65/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_S64.f_A58[0], 2); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A58[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[0] path=preserve:P7/S66/S65/S64/A58[0]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_S64.f_A58[1], 2); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A58[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[1] path=preserve:P7/S66/S65/S64/A58[1]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_S64.f_A60[0], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A60[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[0] path=preserve:P7/S66/S65/S64/A60[0]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_S64.f_A60[1], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A60[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[1] path=preserve:P7/S66/S65/S64/A60[1]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_S64.f_A60[2], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A60[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59[2] path=preserve:P7/S66/S65/S64/A60[2]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_S64.f_L61, 4); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_L61, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=preserve:P7/S66/S65/S64/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_S64.f_A63[0], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A63[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[0] path=preserve:P7/S66/S65/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_S65.f_S64.f_A63[1], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A63[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[1] path=preserve:P7/S66/S65/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v, 8); memcpy(&af_w, &af_wp_P8.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67 path=preserve:P8/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_L68, 4); memcpy(&af_w, &af_wp_P9.v.f_L68, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L68 path=preserve:P9/S70/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_L69, 4); memcpy(&af_w, &af_wp_P9.v.f_L69, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=preserve:P9/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 8); memcpy(&af_w, &af_exp, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L71 path=RET/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v, af_wl_P5.v, af_wl_P6.v, af_wl_P7.v, af_wl_P8.v, af_wl_P9.v);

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
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 2); memcpy(&af_w, &af_wl_P0.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 2); memcpy(&af_w, &af_wl_P1.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 4); memcpy(&af_w, &af_wl_P2.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P2/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 2); memcpy(&af_w, &af_wl_P3.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P3/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L4, 8); memcpy(&af_w, &af_wl_P4.v.f_L4, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P4/S24/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_L5, 4); memcpy(&af_w, &af_wl_P4.v.f_S14.f_L5, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P4/S24/S14/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_A7[0], 1); memcpy(&af_w, &af_wl_P4.v.f_S14.f_A7[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=P4/S24/S14/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_A7[1], 1); memcpy(&af_w, &af_wl_P4.v.f_S14.f_A7[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=P4/S24/S14/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_A7[2], 1); memcpy(&af_w, &af_wl_P4.v.f_S14.f_A7[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[2] path=P4/S24/S14/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_A9[0], 2); memcpy(&af_w, &af_wl_P4.v.f_S14.f_A9[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0] path=P4/S24/S14/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_S13.f_L10, 8); memcpy(&af_w, &af_wl_P4.v.f_S14.f_S13.f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=P4/S24/S14/S13/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_S13.f_A12[0], 8); memcpy(&af_w, &af_wl_P4.v.f_S14.f_S13.f_A12[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=P4/S24/S14/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S14.f_S13.f_A12[1], 8); memcpy(&af_w, &af_wl_P4.v.f_S14.f_S13.f_A12[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=P4/S24/S14/S13/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L15, 4); memcpy(&af_w, &af_wl_P4.v.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=P4/S24/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_L16, 4); memcpy(&af_w, &af_wl_P4.v.f_S21.f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P4/S24/S21/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A18[0], 8); memcpy(&af_w, &af_wl_P4.v.f_S21.f_A18[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0] path=P4/S24/S21/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A18[1], 8); memcpy(&af_w, &af_wl_P4.v.f_S21.f_A18[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[1] path=P4/S24/S21/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A18[2], 8); memcpy(&af_w, &af_wl_P4.v.f_S21.f_A18[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[2] path=P4/S24/S21/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A18[3], 8); memcpy(&af_w, &af_wl_P4.v.f_S21.f_A18[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[3] path=P4/S24/S21/A18[3]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A20[0], 8); memcpy(&af_w, &af_wl_P4.v.f_S21.f_A20[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=P4/S24/S21/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S21.f_A20[1], 8); memcpy(&af_w, &af_wl_P4.v.f_S21.f_A20[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=P4/S24/S21/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A23[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A23[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=P4/S24/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 4); memcpy(&af_w, &af_wl_P5.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P5/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A27[0], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A27[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=P6/S42/S38/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A27[1], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A27[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[1] path=P6/S42/S38/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A27[2], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A27[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[2] path=P6/S42/S38/A27[2]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A29[0], 1); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A29[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=P6/S42/S38/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A29[1], 1); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A29[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=P6/S42/S38/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A29[2], 1); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A29[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=P6/S42/S38/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A29[3], 1); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A29[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[3] path=P6/S42/S38/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A31[0], 2); memcpy(&af_w, &af_wl_P6.v.f_S38.f_S34.f_A31[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0] path=P6/S42/S38/S34/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A31[1], 2); memcpy(&af_w, &af_wl_P6.v.f_S38.f_S34.f_A31[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[1] path=P6/S42/S38/S34/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A31[2], 2); memcpy(&af_w, &af_wl_P6.v.f_S38.f_S34.f_A31[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[2] path=P6/S42/S38/S34/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A31[3], 2); memcpy(&af_w, &af_wl_P6.v.f_S38.f_S34.f_A31[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[3] path=P6/S42/S38/S34/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A33[0], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_S34.f_A33[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0] path=P6/S42/S38/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A33[1], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_S34.f_A33[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[1] path=P6/S42/S38/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A33[2], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_S34.f_A33[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[2] path=P6/S42/S38/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_S34.f_A33[3], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_S34.f_A33[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[3] path=P6/S42/S38/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_L35, 2); memcpy(&af_w, &af_wl_P6.v.f_S38.f_L35, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P6/S42/S38/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A37[0], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A37[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=P6/S42/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A37[1], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A37[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[1] path=P6/S42/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A37[2], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A37[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[2] path=P6/S42/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S38.f_A37[3], 4); memcpy(&af_w, &af_wl_P6.v.f_S38.f_A37[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[3] path=P6/S42/S38/A37[3]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S40.f_L39, 4); memcpy(&af_w, &af_wl_P6.v.f_S40.f_L39, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=P6/S42/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L41, 8); memcpy(&af_w, &af_wl_P6.v.f_L41, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=P6/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L43, 1); memcpy(&af_w, &af_wl_P7.v.f_L43, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=P7/S66/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L44, 2); memcpy(&af_w, &af_wl_P7.v.f_L44, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=P7/S66/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A46[0], 2); memcpy(&af_w, &af_wl_P7.v.f_S53.f_S51.f_A46[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0] path=P7/S66/S53/S51/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A46[1], 2); memcpy(&af_w, &af_wl_P7.v.f_S53.f_S51.f_A46[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[1] path=P7/S66/S53/S51/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A46[2], 2); memcpy(&af_w, &af_wl_P7.v.f_S53.f_S51.f_A46[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[2] path=P7/S66/S53/S51/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A46[3], 2); memcpy(&af_w, &af_wl_P7.v.f_S53.f_S51.f_A46[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[3] path=P7/S66/S53/S51/A46[3]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_L47, 1); memcpy(&af_w, &af_wl_P7.v.f_S53.f_S51.f_L47, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=P7/S66/S53/S51/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_L48, 4); memcpy(&af_w, &af_wl_P7.v.f_S53.f_S51.f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=P7/S66/S53/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A50[0], 8); memcpy(&af_w, &af_wl_P7.v.f_S53.f_S51.f_A50[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[0] path=P7/S66/S53/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_S51.f_A50[1], 8); memcpy(&af_w, &af_wl_P7.v.f_S53.f_S51.f_A50[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[1] path=P7/S66/S53/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S53.f_L52, 8); memcpy(&af_w, &af_wl_P7.v.f_S53.f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=P7/S66/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[0], 1); memcpy(&af_w, &af_wl_P7.v.f_A55[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=P7/S66/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[1], 1); memcpy(&af_w, &af_wl_P7.v.f_A55[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[1] path=P7/S66/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[2], 1); memcpy(&af_w, &af_wl_P7.v.f_A55[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[2] path=P7/S66/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[3], 1); memcpy(&af_w, &af_wl_P7.v.f_A55[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[3] path=P7/S66/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_L56, 4); memcpy(&af_w, &af_wl_P7.v.f_S65.f_L56, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=P7/S66/S65/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A58[0], 2); memcpy(&af_w, &af_wl_P7.v.f_S65.f_S64.f_A58[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[0] path=P7/S66/S65/S64/A58[0]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A58[1], 2); memcpy(&af_w, &af_wl_P7.v.f_S65.f_S64.f_A58[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[1] path=P7/S66/S65/S64/A58[1]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A60[0], 8); memcpy(&af_w, &af_wl_P7.v.f_S65.f_S64.f_A60[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[0] path=P7/S66/S65/S64/A60[0]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A60[1], 8); memcpy(&af_w, &af_wl_P7.v.f_S65.f_S64.f_A60[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[1] path=P7/S66/S65/S64/A60[1]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A60[2], 8); memcpy(&af_w, &af_wl_P7.v.f_S65.f_S64.f_A60[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[2] path=P7/S66/S65/S64/A60[2]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_L61, 4); memcpy(&af_w, &af_wl_P7.v.f_S65.f_S64.f_L61, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=P7/S66/S65/S64/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A63[0], 8); memcpy(&af_w, &af_wl_P7.v.f_S65.f_S64.f_A63[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[0] path=P7/S66/S65/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_S65.f_S64.f_A63[1], 8); memcpy(&af_w, &af_wl_P7.v.f_S65.f_S64.f_A63[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[1] path=P7/S66/S65/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 8); memcpy(&af_w, &af_wl_P8.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67 path=P8/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L68, 4); memcpy(&af_w, &af_wl_P9.v.f_L68, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L68 path=P9/S70/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L69, 4); memcpy(&af_w, &af_wl_P9.v.f_L69, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=P9/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 2); memcpy(&af_w, &af_wp_P0.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 2); memcpy(&af_w, &af_wp_P1.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 4); memcpy(&af_w, &af_wp_P2.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P2/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v, 2); memcpy(&af_w, &af_wp_P3.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P3/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L4, 8); memcpy(&af_w, &af_wp_P4.v.f_L4, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P4/S24/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S14.f_L5, 4); memcpy(&af_w, &af_wp_P4.v.f_S14.f_L5, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P4/S24/S14/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S14.f_A7[0], 1); memcpy(&af_w, &af_wp_P4.v.f_S14.f_A7[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=preserve-closure:P4/S24/S14/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S14.f_A7[1], 1); memcpy(&af_w, &af_wp_P4.v.f_S14.f_A7[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=preserve-closure:P4/S24/S14/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S14.f_A7[2], 1); memcpy(&af_w, &af_wp_P4.v.f_S14.f_A7[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[2] path=preserve-closure:P4/S24/S14/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S14.f_A9[0], 2); memcpy(&af_w, &af_wp_P4.v.f_S14.f_A9[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0] path=preserve-closure:P4/S24/S14/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S14.f_S13.f_L10, 8); memcpy(&af_w, &af_wp_P4.v.f_S14.f_S13.f_L10, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=preserve-closure:P4/S24/S14/S13/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S14.f_S13.f_A12[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S14.f_S13.f_A12[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=preserve-closure:P4/S24/S14/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S14.f_S13.f_A12[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S14.f_S13.f_A12[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=preserve-closure:P4/S24/S14/S13/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L15, 4); memcpy(&af_w, &af_wp_P4.v.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=preserve-closure:P4/S24/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S21.f_L16, 4); memcpy(&af_w, &af_wp_P4.v.f_S21.f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P4/S24/S21/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S21.f_A18[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A18[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0] path=preserve-closure:P4/S24/S21/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S21.f_A18[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A18[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[1] path=preserve-closure:P4/S24/S21/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S21.f_A18[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A18[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[2] path=preserve-closure:P4/S24/S21/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S21.f_A18[3], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A18[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[3] path=preserve-closure:P4/S24/S21/A18[3]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S21.f_A20[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A20[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=preserve-closure:P4/S24/S21/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S21.f_A20[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S21.f_A20[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=preserve-closure:P4/S24/S21/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A23[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A23[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=preserve-closure:P4/S24/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v, 4); memcpy(&af_w, &af_wp_P5.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P5/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A27[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A27[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=preserve-closure:P6/S42/S38/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A27[1], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A27[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[1] path=preserve-closure:P6/S42/S38/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A27[2], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A27[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[2] path=preserve-closure:P6/S42/S38/A27[2]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A29[0], 1); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A29[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=preserve-closure:P6/S42/S38/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A29[1], 1); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A29[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=preserve-closure:P6/S42/S38/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A29[2], 1); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A29[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=preserve-closure:P6/S42/S38/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A29[3], 1); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A29[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[3] path=preserve-closure:P6/S42/S38/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_S34.f_A31[0], 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A31[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0] path=preserve-closure:P6/S42/S38/S34/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_S34.f_A31[1], 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A31[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[1] path=preserve-closure:P6/S42/S38/S34/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_S34.f_A31[2], 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A31[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[2] path=preserve-closure:P6/S42/S38/S34/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_S34.f_A31[3], 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A31[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[3] path=preserve-closure:P6/S42/S38/S34/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_S34.f_A33[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A33[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0] path=preserve-closure:P6/S42/S38/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_S34.f_A33[1], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A33[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[1] path=preserve-closure:P6/S42/S38/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_S34.f_A33[2], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A33[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[2] path=preserve-closure:P6/S42/S38/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_S34.f_A33[3], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_S34.f_A33[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[3] path=preserve-closure:P6/S42/S38/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_L35, 2); memcpy(&af_w, &af_wp_P6.v.f_S38.f_L35, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P6/S42/S38/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A37[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A37[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=preserve-closure:P6/S42/S38/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A37[1], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A37[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[1] path=preserve-closure:P6/S42/S38/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A37[2], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A37[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[2] path=preserve-closure:P6/S42/S38/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S38.f_A37[3], 4); memcpy(&af_w, &af_wp_P6.v.f_S38.f_A37[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[3] path=preserve-closure:P6/S42/S38/A37[3]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S40.f_L39, 4); memcpy(&af_w, &af_wp_P6.v.f_S40.f_L39, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=preserve-closure:P6/S42/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L41, 8); memcpy(&af_w, &af_wp_P6.v.f_L41, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=preserve-closure:P6/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_L43, 1); memcpy(&af_w, &af_wp_P7.v.f_L43, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=preserve-closure:P7/S66/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_L44, 2); memcpy(&af_w, &af_wp_P7.v.f_L44, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=preserve-closure:P7/S66/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_S51.f_A46[0], 2); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A46[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0] path=preserve-closure:P7/S66/S53/S51/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_S51.f_A46[1], 2); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A46[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[1] path=preserve-closure:P7/S66/S53/S51/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_S51.f_A46[2], 2); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A46[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[2] path=preserve-closure:P7/S66/S53/S51/A46[2]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_S51.f_A46[3], 2); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A46[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[3] path=preserve-closure:P7/S66/S53/S51/A46[3]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_S51.f_L47, 1); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_L47, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=preserve-closure:P7/S66/S53/S51/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_S51.f_L48, 4); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=preserve-closure:P7/S66/S53/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_S51.f_A50[0], 8); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A50[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[0] path=preserve-closure:P7/S66/S53/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_S51.f_A50[1], 8); memcpy(&af_w, &af_wp_P7.v.f_S53.f_S51.f_A50[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[1] path=preserve-closure:P7/S66/S53/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S53.f_L52, 8); memcpy(&af_w, &af_wp_P7.v.f_S53.f_L52, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=preserve-closure:P7/S66/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A55[0], 1); memcpy(&af_w, &af_wp_P7.v.f_A55[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=preserve-closure:P7/S66/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A55[1], 1); memcpy(&af_w, &af_wp_P7.v.f_A55[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[1] path=preserve-closure:P7/S66/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A55[2], 1); memcpy(&af_w, &af_wp_P7.v.f_A55[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[2] path=preserve-closure:P7/S66/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A55[3], 1); memcpy(&af_w, &af_wp_P7.v.f_A55[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[3] path=preserve-closure:P7/S66/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_L56, 4); memcpy(&af_w, &af_wp_P7.v.f_S65.f_L56, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56 path=preserve-closure:P7/S66/S65/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_S64.f_A58[0], 2); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A58[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[0] path=preserve-closure:P7/S66/S65/S64/A58[0]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_S64.f_A58[1], 2); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A58[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[1] path=preserve-closure:P7/S66/S65/S64/A58[1]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_S64.f_A60[0], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A60[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[0] path=preserve-closure:P7/S66/S65/S64/A60[0]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_S64.f_A60[1], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A60[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[1] path=preserve-closure:P7/S66/S65/S64/A60[1]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_S64.f_A60[2], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A60[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59[2] path=preserve-closure:P7/S66/S65/S64/A60[2]/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_S64.f_L61, 4); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_L61, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=preserve-closure:P7/S66/S65/S64/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_S64.f_A63[0], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A63[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[0] path=preserve-closure:P7/S66/S65/S64/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_S65.f_S64.f_A63[1], 8); memcpy(&af_w, &af_wp_P7.v.f_S65.f_S64.f_A63[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[1] path=preserve-closure:P7/S66/S65/S64/A63[1]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v, 8); memcpy(&af_w, &af_wp_P8.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67 path=preserve-closure:P8/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_L68, 4); memcpy(&af_w, &af_wp_P9.v.f_L68, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L68 path=preserve-closure:P9/S70/L68 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_L69, 4); memcpy(&af_w, &af_wp_P9.v.f_L69, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=preserve-closure:P9/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v, 8); memcpy(&af_w, &af_exp, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L71 path=RET/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 8); memcpy(&af_w, &af_rc_cl.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L71 path=cross:RET/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
