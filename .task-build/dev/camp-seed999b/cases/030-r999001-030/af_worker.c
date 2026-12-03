/* AUTO-GENERATED two-direction oracle worker for case r999001-030. */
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

static ffi_type *af_ffi_S11_el[] = {
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_double,
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S11 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S11_el };

static ffi_type *af_ffi_S16_el[] = {
    &af_ffi_S11,
    &ffi_type_sint32,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S16 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S16_el };

static ffi_type *af_ffi_S17_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_uint64,
    &af_ffi_S16,
    NULL
};
static ffi_type af_ffi_S17 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S17_el };

static ffi_type *af_ffi_S23_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S23 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S23_el };

static ffi_type *af_ffi_S25_el[] = {
    &af_ffi_S23,
    &af_ffi_S23,
    &af_ffi_S23,
    &af_ffi_S23,
    NULL
};
static ffi_type af_ffi_S25 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S25_el };

static ffi_type *af_ffi_S33_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S33 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S33_el };

static ffi_type *af_ffi_S36_el[] = {
    &ffi_type_uint16,
    &af_ffi_S33,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S36 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S36_el };

static ffi_type *af_ffi_S39_el[] = {
    &ffi_type_double,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S39 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S39_el };

static ffi_type *af_ffi_S50_el[] = {
    &ffi_type_sint32,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S50 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S50_el };

static ffi_type *af_ffi_S53_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint64,
    &af_ffi_S50,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S53 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S53_el };

static ffi_type *af_ffi_S56_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S56 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S56_el };

static ffi_type *af_ffi_S58_el[] = {
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S58 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S58_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S17, af_off);
        printf("FL S17 %zu %u\n", (size_t)af_ffi_S17.size, (unsigned)af_ffi_S17.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S17.elements[af_i] != NULL) {
                printf("FO S17 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S17 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S36, af_off);
        printf("FL S36 %zu %u\n", (size_t)af_ffi_S36.size, (unsigned)af_ffi_S36.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S36.elements[af_i] != NULL) {
                printf("FO S36 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S36 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
    af_R_t af_r;
    af_r = (float)((p_P2.f_A24[3].f_A22[1]) + (p_P2.f_A24[3].f_A20[0]));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_L0, &af_b, 4); }
    { uint64_t af_b = 0x00000000c0000000ULL; memcpy(&(*dst).f_A2[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_A2[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000bf000000ULL; memcpy(&(*dst).f_A2[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000044800000ULL; memcpy(&(*dst).f_A2[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L3, &af_b, 8); }
    { uint64_t af_b = 0xc008000000000000ULL; memcpy(&(*dst).f_S16.f_S11.f_L4, &af_b, 8); }
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_S16.f_S11.f_A6[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_S16.f_S11.f_A6[1], &af_b, 4); }
    { uint64_t af_b = 0x4004000000000000ULL; memcpy(&(*dst).f_S16.f_S11.f_L7, &af_b, 8); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S16.f_S11.f_L8, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S16.f_S11.f_A10[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S16.f_S11.f_A10[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S16.f_L12, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S16.f_L13, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S16.f_A15[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S16.f_A15[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S16.f_A15[2], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S16.f_A15[3], &af_b, 1); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x3fd0000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A24[0].f_A20[0], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A24[0].f_A20[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A24[0].f_A20[2], &af_b, 1); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_A24[0].f_A22[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A24[0].f_A22[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A24[0].f_A22[2], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A24[1].f_A20[0], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A24[1].f_A20[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A24[1].f_A20[2], &af_b, 1); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A24[1].f_A22[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A24[1].f_A22[1], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A24[1].f_A22[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_A24[2].f_A20[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A24[2].f_A20[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A24[2].f_A20[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A24[2].f_A22[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_A24[2].f_A22[1], &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_A24[2].f_A22[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A24[3].f_A20[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A24[3].f_A20[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A24[3].f_A20[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A24[3].f_A22[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A24[3].f_A22[1], &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_A24[3].f_A22[2], &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_L27, &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S33.f_L28, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S33.f_L29, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S33.f_L30, &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S33.f_A32[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S33.f_A32[1], &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S33.f_A32[2], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_L34, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_L35, &af_b, 8); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_L37, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L38, &af_b, 1); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x4090000000000000ULL; memcpy(&(*dst).f_A41[0], &af_b, 8); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_A41[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_L42, &af_b, 8); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A51[0].f_L43, &af_b, 4); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A51[0].f_L44, &af_b, 8); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_A51[0].f_A46[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_A51[0].f_L47, &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A51[0].f_A49[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L52, &af_b, 2); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A55[0], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A55[1], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A55[2], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A55[3], &af_b, 8); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L57, &af_b, 1); }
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
    printf("AFCASE r999001-030\n");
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
    af_rs_call.g0 = af_guard_magic("ret:call:g0"); af_rs_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_S17;
    af_argtypes[1] = &ffi_type_double;
    af_argtypes[2] = &af_ffi_S25;
    af_argtypes[3] = &ffi_type_uint64;
    af_argtypes[4] = &af_ffi_S36;
    af_argtypes[5] = &af_ffi_S39;
    af_argtypes[6] = &af_ffi_S53;
    af_argtypes[7] = &af_ffi_S56;
    af_argtypes[8] = &af_ffi_S58;
    af_argtypes[9] = NULL;
    ffi_type *af_rtype = &ffi_type_float;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir, 4); memcpy(&af_w, &af_exp, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L59 path=RET/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    af_check_guard(af_rs_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rs_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 4); memcpy(&af_w, &af_wc_P0.v.f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S17/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A2[0], 4); memcpy(&af_w, &af_wc_P0.v.f_A2[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=P0/S17/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A2[1], 4); memcpy(&af_w, &af_wc_P0.v.f_A2[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[1] path=P0/S17/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A2[2], 4); memcpy(&af_w, &af_wc_P0.v.f_A2[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[2] path=P0/S17/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A2[3], 4); memcpy(&af_w, &af_wc_P0.v.f_A2[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[3] path=P0/S17/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L3, 8); memcpy(&af_w, &af_wc_P0.v.f_L3, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P0/S17/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_L4, 8); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S11.f_L4, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P0/S17/S16/S11/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_A6[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S11.f_A6[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P0/S17/S16/S11/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_A6[1], 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S11.f_A6[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=P0/S17/S16/S11/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_L7, 8); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S11.f_L7, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P0/S17/S16/S11/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_L8, 2); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S11.f_L8, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P0/S17/S16/S11/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_A10[0], 8); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S11.f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=P0/S17/S16/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_A10[1], 8); memcpy(&af_w, &af_wc_P0.v.f_S16.f_S11.f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=P0/S17/S16/S11/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L12, 4); memcpy(&af_w, &af_wc_P0.v.f_S16.f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=P0/S17/S16/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L13, 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_L13, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P0/S17/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A15[0], 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_A15[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=P0/S17/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A15[1], 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_A15[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=P0/S17/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A15[2], 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_A15[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[2] path=P0/S17/S16/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A15[3], 1); memcpy(&af_w, &af_wc_P0.v.f_S16.f_A15[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[3] path=P0/S17/S16/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wc_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=P1/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A20[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[0].f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0][0] path=P2/S25/A24[0]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A20[1], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[0].f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0][1] path=P2/S25/A24[0]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A20[2], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[0].f_A20[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0][2] path=P2/S25/A24[0]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A22[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[0].f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0][0] path=P2/S25/A24[0]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A22[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[0].f_A22[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0][1] path=P2/S25/A24[0]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A22[2], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[0].f_A22[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0][2] path=P2/S25/A24[0]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A20[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[1].f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1][0] path=P2/S25/A24[1]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A20[1], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[1].f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1][1] path=P2/S25/A24[1]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A20[2], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[1].f_A20[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1][2] path=P2/S25/A24[1]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A22[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[1].f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1][0] path=P2/S25/A24[1]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A22[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[1].f_A22[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1][1] path=P2/S25/A24[1]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A22[2], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[1].f_A22[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1][2] path=P2/S25/A24[1]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A20[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[2].f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2][0] path=P2/S25/A24[2]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A20[1], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[2].f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2][1] path=P2/S25/A24[2]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A20[2], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[2].f_A20[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2][2] path=P2/S25/A24[2]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A22[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[2].f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[2][0] path=P2/S25/A24[2]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A22[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[2].f_A22[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[2][1] path=P2/S25/A24[2]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A22[2], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[2].f_A22[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[2][2] path=P2/S25/A24[2]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A20[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[3].f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3][0] path=P2/S25/A24[3]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A20[1], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[3].f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3][1] path=P2/S25/A24[3]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A20[2], 1); memcpy(&af_w, &af_wc_P2.v.f_A24[3].f_A20[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3][2] path=P2/S25/A24[3]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A22[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[3].f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[3][0] path=P2/S25/A24[3]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A22[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[3].f_A22[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[3][1] path=P2/S25/A24[3]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A22[2], 8); memcpy(&af_w, &af_wc_P2.v.f_A24[3].f_A22[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[3][2] path=P2/S25/A24[3]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 8); memcpy(&af_w, &af_wc_P3.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P3/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L27, 2); memcpy(&af_w, &af_wc_P4.v.f_L27, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P4/S36/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_L28, 2); memcpy(&af_w, &af_wc_P4.v.f_S33.f_L28, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=P4/S36/S33/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_L29, 8); memcpy(&af_w, &af_wc_P4.v.f_S33.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P4/S36/S33/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_L30, 2); memcpy(&af_w, &af_wc_P4.v.f_S33.f_L30, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=P4/S36/S33/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_A32[0], 8); memcpy(&af_w, &af_wc_P4.v.f_S33.f_A32[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[0] path=P4/S36/S33/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_A32[1], 8); memcpy(&af_w, &af_wc_P4.v.f_S33.f_A32[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[1] path=P4/S36/S33/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_A32[2], 8); memcpy(&af_w, &af_wc_P4.v.f_S33.f_A32[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[2] path=P4/S36/S33/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L34, 8); memcpy(&af_w, &af_wc_P4.v.f_L34, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=P4/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L35, 8); memcpy(&af_w, &af_wc_P4.v.f_L35, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P4/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L37, 8); memcpy(&af_w, &af_wc_P5.v.f_L37, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=P5/S39/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L38, 1); memcpy(&af_w, &af_wc_P5.v.f_L38, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38 path=P5/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A41[0], 8); memcpy(&af_w, &af_wc_P6.v.f_A41[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=P6/S53/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A41[1], 8); memcpy(&af_w, &af_wc_P6.v.f_A41[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[1] path=P6/S53/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L42, 8); memcpy(&af_w, &af_wc_P6.v.f_L42, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=P6/S53/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_L43, 4); memcpy(&af_w, &af_wc_P6.v.f_A51[0].f_L43, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=P6/S53/A51[0]/S50/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_L44, 8); memcpy(&af_w, &af_wc_P6.v.f_A51[0].f_L44, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[0] path=P6/S53/A51[0]/S50/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_A46[0], 2); memcpy(&af_w, &af_wc_P6.v.f_A51[0].f_A46[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0][0] path=P6/S53/A51[0]/S50/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_L47, 1); memcpy(&af_w, &af_wc_P6.v.f_A51[0].f_L47, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47[0] path=P6/S53/A51[0]/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_A49[0], 1); memcpy(&af_w, &af_wc_P6.v.f_A51[0].f_A49[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0][0] path=P6/S53/A51[0]/S50/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L52, 2); memcpy(&af_w, &af_wc_P6.v.f_L52, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=P6/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[0], 8); memcpy(&af_w, &af_wc_P7.v.f_A55[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=P7/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[1], 8); memcpy(&af_w, &af_wc_P7.v.f_A55[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[1] path=P7/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[2], 8); memcpy(&af_w, &af_wc_P7.v.f_A55[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[2] path=P7/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[3], 8); memcpy(&af_w, &af_wc_P7.v.f_A55[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[3] path=P7/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L57, 1); memcpy(&af_w, &af_wc_P8.v.f_L57, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57 path=P8/S58/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S17/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A2[0], 4); memcpy(&af_w, &af_wp_P0.v.f_A2[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=preserve:P0/S17/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A2[1], 4); memcpy(&af_w, &af_wp_P0.v.f_A2[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[1] path=preserve:P0/S17/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A2[2], 4); memcpy(&af_w, &af_wp_P0.v.f_A2[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[2] path=preserve:P0/S17/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A2[3], 4); memcpy(&af_w, &af_wp_P0.v.f_A2[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[3] path=preserve:P0/S17/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L3, 8); memcpy(&af_w, &af_wp_P0.v.f_L3, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P0/S17/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S11.f_L4, 8); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_L4, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P0/S17/S16/S11/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S11.f_A6[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_A6[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P0/S17/S16/S11/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S11.f_A6[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_A6[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=preserve:P0/S17/S16/S11/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S11.f_L7, 8); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_L7, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P0/S17/S16/S11/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S11.f_L8, 2); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_L8, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P0/S17/S16/S11/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S11.f_A10[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=preserve:P0/S17/S16/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_S11.f_A10[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=preserve:P0/S17/S16/S11/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_L12, 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=preserve:P0/S17/S16/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_L13, 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L13, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P0/S17/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_A15[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A15[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=preserve:P0/S17/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_A15[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A15[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=preserve:P0/S17/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_A15[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A15[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[2] path=preserve:P0/S17/S16/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S16.f_A15[3], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A15[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[3] path=preserve:P0/S17/S16/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=preserve:P1/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[0].f_A20[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0][0] path=preserve:P2/S25/A24[0]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[0].f_A20[1], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0][1] path=preserve:P2/S25/A24[0]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[0].f_A20[2], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A20[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0][2] path=preserve:P2/S25/A24[0]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[0].f_A22[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0][0] path=preserve:P2/S25/A24[0]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[0].f_A22[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A22[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0][1] path=preserve:P2/S25/A24[0]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[0].f_A22[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A22[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0][2] path=preserve:P2/S25/A24[0]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[1].f_A20[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1][0] path=preserve:P2/S25/A24[1]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[1].f_A20[1], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1][1] path=preserve:P2/S25/A24[1]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[1].f_A20[2], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A20[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1][2] path=preserve:P2/S25/A24[1]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[1].f_A22[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1][0] path=preserve:P2/S25/A24[1]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[1].f_A22[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A22[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1][1] path=preserve:P2/S25/A24[1]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[1].f_A22[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A22[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1][2] path=preserve:P2/S25/A24[1]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[2].f_A20[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2][0] path=preserve:P2/S25/A24[2]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[2].f_A20[1], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2][1] path=preserve:P2/S25/A24[2]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[2].f_A20[2], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A20[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2][2] path=preserve:P2/S25/A24[2]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[2].f_A22[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[2][0] path=preserve:P2/S25/A24[2]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[2].f_A22[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A22[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[2][1] path=preserve:P2/S25/A24[2]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[2].f_A22[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A22[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[2][2] path=preserve:P2/S25/A24[2]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[3].f_A20[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3][0] path=preserve:P2/S25/A24[3]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[3].f_A20[1], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3][1] path=preserve:P2/S25/A24[3]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[3].f_A20[2], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A20[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3][2] path=preserve:P2/S25/A24[3]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[3].f_A22[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[3][0] path=preserve:P2/S25/A24[3]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[3].f_A22[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A22[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[3][1] path=preserve:P2/S25/A24[3]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A24[3].f_A22[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A22[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[3][2] path=preserve:P2/S25/A24[3]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v, 8); memcpy(&af_w, &af_wp_P3.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P3/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L27, 2); memcpy(&af_w, &af_wp_P4.v.f_L27, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P4/S36/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S33.f_L28, 2); memcpy(&af_w, &af_wp_P4.v.f_S33.f_L28, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=preserve:P4/S36/S33/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S33.f_L29, 8); memcpy(&af_w, &af_wp_P4.v.f_S33.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P4/S36/S33/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S33.f_L30, 2); memcpy(&af_w, &af_wp_P4.v.f_S33.f_L30, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=preserve:P4/S36/S33/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S33.f_A32[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S33.f_A32[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[0] path=preserve:P4/S36/S33/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S33.f_A32[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S33.f_A32[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[1] path=preserve:P4/S36/S33/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S33.f_A32[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S33.f_A32[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31[2] path=preserve:P4/S36/S33/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L34, 8); memcpy(&af_w, &af_wp_P4.v.f_L34, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=preserve:P4/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L35, 8); memcpy(&af_w, &af_wp_P4.v.f_L35, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P4/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L37, 8); memcpy(&af_w, &af_wp_P5.v.f_L37, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=preserve:P5/S39/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L38, 1); memcpy(&af_w, &af_wp_P5.v.f_L38, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38 path=preserve:P5/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A41[0], 8); memcpy(&af_w, &af_wp_P6.v.f_A41[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=preserve:P6/S53/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A41[1], 8); memcpy(&af_w, &af_wp_P6.v.f_A41[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[1] path=preserve:P6/S53/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L42, 8); memcpy(&af_w, &af_wp_P6.v.f_L42, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=preserve:P6/S53/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A51[0].f_L43, 4); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_L43, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=preserve:P6/S53/A51[0]/S50/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A51[0].f_L44, 8); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_L44, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44[0] path=preserve:P6/S53/A51[0]/S50/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A51[0].f_A46[0], 2); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_A46[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45[0][0] path=preserve:P6/S53/A51[0]/S50/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A51[0].f_L47, 1); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_L47, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47[0] path=preserve:P6/S53/A51[0]/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A51[0].f_A49[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_A49[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0][0] path=preserve:P6/S53/A51[0]/S50/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L52, 2); memcpy(&af_w, &af_wp_P6.v.f_L52, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=preserve:P6/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A55[0], 8); memcpy(&af_w, &af_wp_P7.v.f_A55[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=preserve:P7/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A55[1], 8); memcpy(&af_w, &af_wp_P7.v.f_A55[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[1] path=preserve:P7/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A55[2], 8); memcpy(&af_w, &af_wp_P7.v.f_A55[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[2] path=preserve:P7/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A55[3], 8); memcpy(&af_w, &af_wp_P7.v.f_A55[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[3] path=preserve:P7/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L57, 1); memcpy(&af_w, &af_wp_P8.v.f_L57, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57 path=preserve:P8/S58/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 4); memcpy(&af_w, &af_exp, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L59 path=RET/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 4); memcpy(&af_w, &af_wl_P0.v.f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S17/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A2[0], 4); memcpy(&af_w, &af_wl_P0.v.f_A2[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=P0/S17/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A2[1], 4); memcpy(&af_w, &af_wl_P0.v.f_A2[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[1] path=P0/S17/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A2[2], 4); memcpy(&af_w, &af_wl_P0.v.f_A2[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[2] path=P0/S17/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A2[3], 4); memcpy(&af_w, &af_wl_P0.v.f_A2[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[3] path=P0/S17/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L3, 8); memcpy(&af_w, &af_wl_P0.v.f_L3, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P0/S17/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_L4, 8); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S11.f_L4, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P0/S17/S16/S11/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_A6[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S11.f_A6[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P0/S17/S16/S11/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_A6[1], 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S11.f_A6[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=P0/S17/S16/S11/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_L7, 8); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S11.f_L7, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P0/S17/S16/S11/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_L8, 2); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S11.f_L8, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P0/S17/S16/S11/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_A10[0], 8); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S11.f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=P0/S17/S16/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_S11.f_A10[1], 8); memcpy(&af_w, &af_wl_P0.v.f_S16.f_S11.f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=P0/S17/S16/S11/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L12, 4); memcpy(&af_w, &af_wl_P0.v.f_S16.f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=P0/S17/S16/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_L13, 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_L13, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P0/S17/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A15[0], 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_A15[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=P0/S17/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A15[1], 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_A15[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=P0/S17/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A15[2], 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_A15[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[2] path=P0/S17/S16/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S16.f_A15[3], 1); memcpy(&af_w, &af_wl_P0.v.f_S16.f_A15[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[3] path=P0/S17/S16/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wl_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=P1/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A20[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[0].f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0][0] path=P2/S25/A24[0]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A20[1], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[0].f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0][1] path=P2/S25/A24[0]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A20[2], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[0].f_A20[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0][2] path=P2/S25/A24[0]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A22[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[0].f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0][0] path=P2/S25/A24[0]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A22[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[0].f_A22[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0][1] path=P2/S25/A24[0]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[0].f_A22[2], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[0].f_A22[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0][2] path=P2/S25/A24[0]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A20[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[1].f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1][0] path=P2/S25/A24[1]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A20[1], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[1].f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1][1] path=P2/S25/A24[1]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A20[2], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[1].f_A20[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1][2] path=P2/S25/A24[1]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A22[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[1].f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1][0] path=P2/S25/A24[1]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A22[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[1].f_A22[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1][1] path=P2/S25/A24[1]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[1].f_A22[2], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[1].f_A22[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1][2] path=P2/S25/A24[1]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A20[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[2].f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2][0] path=P2/S25/A24[2]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A20[1], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[2].f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2][1] path=P2/S25/A24[2]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A20[2], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[2].f_A20[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2][2] path=P2/S25/A24[2]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A22[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[2].f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[2][0] path=P2/S25/A24[2]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A22[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[2].f_A22[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[2][1] path=P2/S25/A24[2]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[2].f_A22[2], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[2].f_A22[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[2][2] path=P2/S25/A24[2]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A20[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[3].f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3][0] path=P2/S25/A24[3]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A20[1], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[3].f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3][1] path=P2/S25/A24[3]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A20[2], 1); memcpy(&af_w, &af_wl_P2.v.f_A24[3].f_A20[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3][2] path=P2/S25/A24[3]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A22[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[3].f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[3][0] path=P2/S25/A24[3]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A22[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[3].f_A22[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[3][1] path=P2/S25/A24[3]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A24[3].f_A22[2], 8); memcpy(&af_w, &af_wl_P2.v.f_A24[3].f_A22[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[3][2] path=P2/S25/A24[3]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 8); memcpy(&af_w, &af_wl_P3.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P3/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L27, 2); memcpy(&af_w, &af_wl_P4.v.f_L27, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P4/S36/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_L28, 2); memcpy(&af_w, &af_wl_P4.v.f_S33.f_L28, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=P4/S36/S33/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_L29, 8); memcpy(&af_w, &af_wl_P4.v.f_S33.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P4/S36/S33/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_L30, 2); memcpy(&af_w, &af_wl_P4.v.f_S33.f_L30, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=P4/S36/S33/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_A32[0], 8); memcpy(&af_w, &af_wl_P4.v.f_S33.f_A32[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[0] path=P4/S36/S33/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_A32[1], 8); memcpy(&af_w, &af_wl_P4.v.f_S33.f_A32[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[1] path=P4/S36/S33/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S33.f_A32[2], 8); memcpy(&af_w, &af_wl_P4.v.f_S33.f_A32[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[2] path=P4/S36/S33/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L34, 8); memcpy(&af_w, &af_wl_P4.v.f_L34, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=P4/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L35, 8); memcpy(&af_w, &af_wl_P4.v.f_L35, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P4/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L37, 8); memcpy(&af_w, &af_wl_P5.v.f_L37, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=P5/S39/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L38, 1); memcpy(&af_w, &af_wl_P5.v.f_L38, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38 path=P5/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A41[0], 8); memcpy(&af_w, &af_wl_P6.v.f_A41[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=P6/S53/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A41[1], 8); memcpy(&af_w, &af_wl_P6.v.f_A41[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[1] path=P6/S53/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L42, 8); memcpy(&af_w, &af_wl_P6.v.f_L42, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=P6/S53/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_L43, 4); memcpy(&af_w, &af_wl_P6.v.f_A51[0].f_L43, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=P6/S53/A51[0]/S50/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_L44, 8); memcpy(&af_w, &af_wl_P6.v.f_A51[0].f_L44, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[0] path=P6/S53/A51[0]/S50/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_A46[0], 2); memcpy(&af_w, &af_wl_P6.v.f_A51[0].f_A46[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0][0] path=P6/S53/A51[0]/S50/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_L47, 1); memcpy(&af_w, &af_wl_P6.v.f_A51[0].f_L47, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47[0] path=P6/S53/A51[0]/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A51[0].f_A49[0], 1); memcpy(&af_w, &af_wl_P6.v.f_A51[0].f_A49[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0][0] path=P6/S53/A51[0]/S50/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L52, 2); memcpy(&af_w, &af_wl_P6.v.f_L52, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=P6/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[0], 8); memcpy(&af_w, &af_wl_P7.v.f_A55[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=P7/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[1], 8); memcpy(&af_w, &af_wl_P7.v.f_A55[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[1] path=P7/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[2], 8); memcpy(&af_w, &af_wl_P7.v.f_A55[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[2] path=P7/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A55[3], 8); memcpy(&af_w, &af_wl_P7.v.f_A55[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[3] path=P7/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L57, 1); memcpy(&af_w, &af_wl_P8.v.f_L57, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57 path=P8/S58/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S17/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A2[0], 4); memcpy(&af_w, &af_wp_P0.v.f_A2[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=preserve-closure:P0/S17/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A2[1], 4); memcpy(&af_w, &af_wp_P0.v.f_A2[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[1] path=preserve-closure:P0/S17/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A2[2], 4); memcpy(&af_w, &af_wp_P0.v.f_A2[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[2] path=preserve-closure:P0/S17/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A2[3], 4); memcpy(&af_w, &af_wp_P0.v.f_A2[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[3] path=preserve-closure:P0/S17/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L3, 8); memcpy(&af_w, &af_wp_P0.v.f_L3, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P0/S17/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S11.f_L4, 8); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_L4, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P0/S17/S16/S11/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S11.f_A6[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_A6[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P0/S17/S16/S11/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S11.f_A6[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_A6[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=preserve-closure:P0/S17/S16/S11/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S11.f_L7, 8); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_L7, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P0/S17/S16/S11/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S11.f_L8, 2); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_L8, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P0/S17/S16/S11/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S11.f_A10[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=preserve-closure:P0/S17/S16/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_S11.f_A10[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S16.f_S11.f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=preserve-closure:P0/S17/S16/S11/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_L12, 4); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=preserve-closure:P0/S17/S16/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_L13, 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_L13, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P0/S17/S16/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_A15[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A15[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=preserve-closure:P0/S17/S16/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_A15[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A15[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=preserve-closure:P0/S17/S16/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_A15[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A15[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[2] path=preserve-closure:P0/S17/S16/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S16.f_A15[3], 1); memcpy(&af_w, &af_wp_P0.v.f_S16.f_A15[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[3] path=preserve-closure:P0/S17/S16/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=preserve-closure:P1/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[0].f_A20[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0][0] path=preserve-closure:P2/S25/A24[0]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[0].f_A20[1], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0][1] path=preserve-closure:P2/S25/A24[0]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[0].f_A20[2], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A20[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0][2] path=preserve-closure:P2/S25/A24[0]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[0].f_A22[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0][0] path=preserve-closure:P2/S25/A24[0]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[0].f_A22[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A22[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0][1] path=preserve-closure:P2/S25/A24[0]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[0].f_A22[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[0].f_A22[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0][2] path=preserve-closure:P2/S25/A24[0]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[1].f_A20[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1][0] path=preserve-closure:P2/S25/A24[1]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[1].f_A20[1], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1][1] path=preserve-closure:P2/S25/A24[1]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[1].f_A20[2], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A20[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1][2] path=preserve-closure:P2/S25/A24[1]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[1].f_A22[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1][0] path=preserve-closure:P2/S25/A24[1]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[1].f_A22[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A22[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1][1] path=preserve-closure:P2/S25/A24[1]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[1].f_A22[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[1].f_A22[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1][2] path=preserve-closure:P2/S25/A24[1]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[2].f_A20[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2][0] path=preserve-closure:P2/S25/A24[2]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[2].f_A20[1], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2][1] path=preserve-closure:P2/S25/A24[2]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[2].f_A20[2], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A20[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2][2] path=preserve-closure:P2/S25/A24[2]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[2].f_A22[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[2][0] path=preserve-closure:P2/S25/A24[2]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[2].f_A22[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A22[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[2][1] path=preserve-closure:P2/S25/A24[2]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[2].f_A22[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[2].f_A22[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[2][2] path=preserve-closure:P2/S25/A24[2]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[3].f_A20[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3][0] path=preserve-closure:P2/S25/A24[3]/S23/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[3].f_A20[1], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3][1] path=preserve-closure:P2/S25/A24[3]/S23/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[3].f_A20[2], 1); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A20[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3][2] path=preserve-closure:P2/S25/A24[3]/S23/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[3].f_A22[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[3][0] path=preserve-closure:P2/S25/A24[3]/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[3].f_A22[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A22[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[3][1] path=preserve-closure:P2/S25/A24[3]/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A24[3].f_A22[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A24[3].f_A22[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[3][2] path=preserve-closure:P2/S25/A24[3]/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v, 8); memcpy(&af_w, &af_wp_P3.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P3/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L27, 2); memcpy(&af_w, &af_wp_P4.v.f_L27, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P4/S36/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S33.f_L28, 2); memcpy(&af_w, &af_wp_P4.v.f_S33.f_L28, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=preserve-closure:P4/S36/S33/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S33.f_L29, 8); memcpy(&af_w, &af_wp_P4.v.f_S33.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P4/S36/S33/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S33.f_L30, 2); memcpy(&af_w, &af_wp_P4.v.f_S33.f_L30, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=preserve-closure:P4/S36/S33/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S33.f_A32[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S33.f_A32[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[0] path=preserve-closure:P4/S36/S33/A32[0]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S33.f_A32[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S33.f_A32[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[1] path=preserve-closure:P4/S36/S33/A32[1]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S33.f_A32[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S33.f_A32[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31[2] path=preserve-closure:P4/S36/S33/A32[2]/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L34, 8); memcpy(&af_w, &af_wp_P4.v.f_L34, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=preserve-closure:P4/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L35, 8); memcpy(&af_w, &af_wp_P4.v.f_L35, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P4/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L37, 8); memcpy(&af_w, &af_wp_P5.v.f_L37, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=preserve-closure:P5/S39/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L38, 1); memcpy(&af_w, &af_wp_P5.v.f_L38, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38 path=preserve-closure:P5/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A41[0], 8); memcpy(&af_w, &af_wp_P6.v.f_A41[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=preserve-closure:P6/S53/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A41[1], 8); memcpy(&af_w, &af_wp_P6.v.f_A41[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[1] path=preserve-closure:P6/S53/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L42, 8); memcpy(&af_w, &af_wp_P6.v.f_L42, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=preserve-closure:P6/S53/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A51[0].f_L43, 4); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_L43, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=preserve-closure:P6/S53/A51[0]/S50/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A51[0].f_L44, 8); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_L44, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44[0] path=preserve-closure:P6/S53/A51[0]/S50/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A51[0].f_A46[0], 2); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_A46[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45[0][0] path=preserve-closure:P6/S53/A51[0]/S50/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A51[0].f_L47, 1); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_L47, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47[0] path=preserve-closure:P6/S53/A51[0]/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A51[0].f_A49[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A51[0].f_A49[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0][0] path=preserve-closure:P6/S53/A51[0]/S50/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L52, 2); memcpy(&af_w, &af_wp_P6.v.f_L52, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=preserve-closure:P6/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A55[0], 8); memcpy(&af_w, &af_wp_P7.v.f_A55[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=preserve-closure:P7/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A55[1], 8); memcpy(&af_w, &af_wp_P7.v.f_A55[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[1] path=preserve-closure:P7/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A55[2], 8); memcpy(&af_w, &af_wp_P7.v.f_A55[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[2] path=preserve-closure:P7/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A55[3], 8); memcpy(&af_w, &af_wp_P7.v.f_A55[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[3] path=preserve-closure:P7/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L57, 1); memcpy(&af_w, &af_wp_P8.v.f_L57, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57 path=preserve-closure:P8/S58/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v, 4); memcpy(&af_w, &af_exp, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L59 path=RET/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 4); memcpy(&af_w, &af_rc_cl.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L59 path=cross:RET/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
