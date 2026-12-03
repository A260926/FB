/* AUTO-GENERATED two-direction oracle worker for case r3016-027. */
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

static ffi_type *af_ffi_S12_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S12 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S12_el };

static ffi_type *af_ffi_S22_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S22 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S22_el };

static ffi_type *af_ffi_S25_el[] = {
    &ffi_type_uint16,
    &af_ffi_S12,
    &ffi_type_uint64,
    &af_ffi_S22,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S25 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S25_el };

static ffi_type *af_ffi_S26_el[] = {
    &ffi_type_double,
    &ffi_type_uint64,
    &af_ffi_S25,
    NULL
};
static ffi_type af_ffi_S26 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S26_el };

static ffi_type *af_ffi_S32_el[] = {
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S32 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S32_el };

static ffi_type *af_ffi_S36_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S36 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S36_el };

static ffi_type *af_ffi_S40_el[] = {
    &ffi_type_double,
    &af_ffi_S36,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S40 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S40_el };

static ffi_type *af_ffi_S48_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S48 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S48_el };

static ffi_type *af_ffi_S56_el[] = {
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S56 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S56_el };

static ffi_type *af_ffi_S62_el[] = {
    &ffi_type_double,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S62 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S62_el };

static ffi_type *af_ffi_S65_el[] = {
    &ffi_type_uint16,
    &af_ffi_S56,
    &af_ffi_S62,
    &ffi_type_sint32,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S65 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S65_el };

static ffi_type *af_ffi_S68_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S68 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S68_el };

static ffi_type *af_ffi_S72_el[] = {
    &ffi_type_uint64,
    &ffi_type_sint32,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S72 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S72_el };

static void af_emit_ffi_layout(void) {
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S72, af_off);
        printf("FL S72 %zu %u\n", (size_t)af_ffi_S72.size, (unsigned)af_ffi_S72.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S72.elements[af_i] != NULL) {
                printf("FO S72 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S72 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
    af_R_t af_r;
    af_r = (uint64_t)((p_P11.f_L71) + (p_P11.f_L71));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0xbfe0000000000000ULL; memcpy(&(*dst).f_L0, &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_L1, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S25.f_L2, &af_b, 2); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S25.f_S12.f_A4[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S25.f_S12.f_A4[1], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S25.f_S12.f_A4[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S25.f_S12.f_A6[0], &af_b, 1); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S25.f_S12.f_A8[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S25.f_S12.f_A8[1], &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S25.f_S12.f_A8[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S25.f_S12.f_A8[3], &af_b, 8); }
    { uint64_t af_b = 0x0000000041fd0000ULL; memcpy(&(*dst).f_S25.f_S12.f_A10[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S25.f_S12.f_L11, &af_b, 4); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S25.f_L13, &af_b, 8); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_S25.f_S22.f_L14, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S25.f_S22.f_A16[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S25.f_S22.f_A16[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S25.f_S22.f_A16[2], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S25.f_S22.f_A18[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S25.f_S22.f_A20[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S25.f_S22.f_A20[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S25.f_S22.f_L21, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S25.f_A24[0], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S25.f_A24[1], &af_b, 2); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x4004000000000000ULL; memcpy(&(*dst).f_L29, &af_b, 8); }
    { uint64_t af_b = 0x00000000c0400000ULL; memcpy(&(*dst).f_A31[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_A31[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_A31[2], &af_b, 4); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x4070000000000000ULL; memcpy(&(*dst).f_L34, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S36.f_L35, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A38[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A38[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L39, &af_b, 2); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x401f000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x3fc0000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L43, &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L44, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L45, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A47[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A47[1], &af_b, 2); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L49, &af_b, 2); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S56.f_L50, &af_b, 8); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_S56.f_L51, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S56.f_L52, &af_b, 1); }
    { uint64_t af_b = 0x000000003e000000ULL; memcpy(&(*dst).f_S56.f_L53, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S56.f_A55[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S56.f_A55[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S56.f_A55[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S56.f_A55[3], &af_b, 2); }
    { uint64_t af_b = 0x4004000000000000ULL; memcpy(&(*dst).f_S62.f_A58[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S62.f_L59, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S62.f_L60, &af_b, 2); }
    { uint64_t af_b = 0x0000000044800000ULL; memcpy(&(*dst).f_S62.f_L61, &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_L63, &af_b, 4); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_L64, &af_b, 2); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A67[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A67[1], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A67[2], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A67[3], &af_b, 4); }
}

static void af_load_P11(af_arg_P11_t *dst) {
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_L69, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L70, &af_b, 4); }
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_L71, &af_b, 8); }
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
    printf("AFCASE r3016-027\n");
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
    af_argtypes[0] = &af_ffi_S26;
    af_argtypes[1] = &ffi_type_uint64;
    af_argtypes[2] = &ffi_type_sint8;
    af_argtypes[3] = &af_ffi_S32;
    af_argtypes[4] = &ffi_type_sint32;
    af_argtypes[5] = &af_ffi_S40;
    af_argtypes[6] = &ffi_type_double;
    af_argtypes[7] = &ffi_type_double;
    af_argtypes[8] = &af_ffi_S48;
    af_argtypes[9] = &af_ffi_S65;
    af_argtypes[10] = &af_ffi_S68;
    af_argtypes[11] = &af_ffi_S72;
    af_argtypes[12] = NULL;
    ffi_type *af_rtype = &ffi_type_uint64;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir, 8); memcpy(&af_w, &af_exp, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L73 path=RET/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 8); memcpy(&af_w, &af_wc_P0.v.f_L0, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S26/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L1, 8); memcpy(&af_w, &af_wc_P0.v.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P0/S26/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_L2, 2); memcpy(&af_w, &af_wc_P0.v.f_S25.f_L2, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P0/S26/S25/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A4[0], 8); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0] path=P0/S26/S25/S12/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A4[1], 8); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1] path=P0/S26/S25/S12/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A4[2], 8); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A4[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2] path=P0/S26/S25/S12/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A6[0], 1); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P0/S26/S25/S12/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A8[0], 8); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A8[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[0] path=P0/S26/S25/S12/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A8[1], 8); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A8[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[1] path=P0/S26/S25/S12/A8[1]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A8[2], 8); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A8[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[2] path=P0/S26/S25/S12/A8[2]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A8[3], 8); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A8[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[3] path=P0/S26/S25/S12/A8[3]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A10[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_A10[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=P0/S26/S25/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_L11, 4); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S12.f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P0/S26/S25/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_L13, 8); memcpy(&af_w, &af_wc_P0.v.f_S25.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P0/S26/S25/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_L14, 4); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S22.f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P0/S26/S25/S22/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A16[0], 1); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S22.f_A16[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[0] path=P0/S26/S25/S22/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A16[1], 1); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S22.f_A16[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[1] path=P0/S26/S25/S22/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A16[2], 1); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S22.f_A16[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[2] path=P0/S26/S25/S22/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A18[0], 1); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S22.f_A18[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0] path=P0/S26/S25/S22/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A20[0], 1); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S22.f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=P0/S26/S25/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A20[1], 1); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S22.f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=P0/S26/S25/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_L21, 1); memcpy(&af_w, &af_wc_P0.v.f_S25.f_S22.f_L21, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P0/S26/S25/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_A24[0], 2); memcpy(&af_w, &af_wc_P0.v.f_S25.f_A24[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0] path=P0/S26/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_A24[1], 2); memcpy(&af_w, &af_wc_P0.v.f_S25.f_A24[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1] path=P0/S26/S25/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wc_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P1/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 1); memcpy(&af_w, &af_wc_P2.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=P2/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L29, 8); memcpy(&af_w, &af_wc_P3.v.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P3/S32/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A31[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A31[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0] path=P3/S32/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A31[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A31[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[1] path=P3/S32/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A31[2], 4); memcpy(&af_w, &af_wc_P3.v.f_A31[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[2] path=P3/S32/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wc_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P4/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L34, 8); memcpy(&af_w, &af_wc_P5.v.f_L34, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=P5/S40/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S36.f_L35, 4); memcpy(&af_w, &af_wc_P5.v.f_S36.f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P5/S40/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A38[0], 8); memcpy(&af_w, &af_wc_P5.v.f_A38[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=P5/S40/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A38[1], 8); memcpy(&af_w, &af_wc_P5.v.f_A38[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[1] path=P5/S40/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L39, 2); memcpy(&af_w, &af_wc_P5.v.f_L39, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=P5/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 8); memcpy(&af_w, &af_wc_P6.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=P6/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 8); memcpy(&af_w, &af_wc_P7.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=P7/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L43, 2); memcpy(&af_w, &af_wc_P8.v.f_L43, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=P8/S48/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L44, 8); memcpy(&af_w, &af_wc_P8.v.f_L44, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=P8/S48/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L45, 4); memcpy(&af_w, &af_wc_P8.v.f_L45, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=P8/S48/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A47[0], 2); memcpy(&af_w, &af_wc_P8.v.f_A47[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0] path=P8/S48/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A47[1], 2); memcpy(&af_w, &af_wc_P8.v.f_A47[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1] path=P8/S48/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L49, 2); memcpy(&af_w, &af_wc_P9.v.f_L49, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=P9/S65/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_L50, 8); memcpy(&af_w, &af_wc_P9.v.f_S56.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=P9/S65/S56/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_L51, 8); memcpy(&af_w, &af_wc_P9.v.f_S56.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=P9/S65/S56/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_L52, 1); memcpy(&af_w, &af_wc_P9.v.f_S56.f_L52, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=P9/S65/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_L53, 4); memcpy(&af_w, &af_wc_P9.v.f_S56.f_L53, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53 path=P9/S65/S56/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_A55[0], 2); memcpy(&af_w, &af_wc_P9.v.f_S56.f_A55[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=P9/S65/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_A55[1], 2); memcpy(&af_w, &af_wc_P9.v.f_S56.f_A55[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[1] path=P9/S65/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_A55[2], 2); memcpy(&af_w, &af_wc_P9.v.f_S56.f_A55[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[2] path=P9/S65/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_A55[3], 2); memcpy(&af_w, &af_wc_P9.v.f_S56.f_A55[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[3] path=P9/S65/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S62.f_A58[0], 8); memcpy(&af_w, &af_wc_P9.v.f_S62.f_A58[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[0] path=P9/S65/S62/A58[0]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S62.f_L59, 4); memcpy(&af_w, &af_wc_P9.v.f_S62.f_L59, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=P9/S65/S62/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S62.f_L60, 2); memcpy(&af_w, &af_wc_P9.v.f_S62.f_L60, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=P9/S65/S62/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S62.f_L61, 4); memcpy(&af_w, &af_wc_P9.v.f_S62.f_L61, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=P9/S65/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L63, 4); memcpy(&af_w, &af_wc_P9.v.f_L63, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63 path=P9/S65/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L64, 2); memcpy(&af_w, &af_wc_P9.v.f_L64, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L64 path=P9/S65/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A67[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A67[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66[0] path=P10/S68/A67[0]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A67[1], 4); memcpy(&af_w, &af_wc_P10.v.f_A67[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66[1] path=P10/S68/A67[1]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A67[2], 4); memcpy(&af_w, &af_wc_P10.v.f_A67[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66[2] path=P10/S68/A67[2]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A67[3], 4); memcpy(&af_w, &af_wc_P10.v.f_A67[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66[3] path=P10/S68/A67[3]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L69, 8); memcpy(&af_w, &af_wc_P11.v.f_L69, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=P11/S72/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L70, 4); memcpy(&af_w, &af_wc_P11.v.f_L70, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L70 path=P11/S72/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L71, 8); memcpy(&af_w, &af_wc_P11.v.f_L71, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71 path=P11/S72/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L0, 8); memcpy(&af_w, &af_wp_P0.v.f_L0, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S26/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L1, 8); memcpy(&af_w, &af_wp_P0.v.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P0/S26/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_L2, 2); memcpy(&af_w, &af_wp_P0.v.f_S25.f_L2, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P0/S26/S25/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A4[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A4[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0] path=preserve:P0/S26/S25/S12/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A4[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A4[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1] path=preserve:P0/S26/S25/S12/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A4[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A4[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2] path=preserve:P0/S26/S25/S12/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A6[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P0/S26/S25/S12/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A8[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A8[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[0] path=preserve:P0/S26/S25/S12/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A8[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A8[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[1] path=preserve:P0/S26/S25/S12/A8[1]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A8[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A8[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[2] path=preserve:P0/S26/S25/S12/A8[2]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A8[3], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A8[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[3] path=preserve:P0/S26/S25/S12/A8[3]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_A10[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A10[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=preserve:P0/S26/S25/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S12.f_L11, 4); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P0/S26/S25/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_L13, 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P0/S26/S25/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S22.f_L14, 4); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P0/S26/S25/S22/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S22.f_A16[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A16[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[0] path=preserve:P0/S26/S25/S22/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S22.f_A16[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A16[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[1] path=preserve:P0/S26/S25/S22/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S22.f_A16[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A16[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[2] path=preserve:P0/S26/S25/S22/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S22.f_A18[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A18[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0] path=preserve:P0/S26/S25/S22/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S22.f_A20[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=preserve:P0/S26/S25/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S22.f_A20[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A20[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=preserve:P0/S26/S25/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_S22.f_L21, 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_L21, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P0/S26/S25/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_A24[0], 2); memcpy(&af_w, &af_wp_P0.v.f_S25.f_A24[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0] path=preserve:P0/S26/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S25.f_A24[1], 2); memcpy(&af_w, &af_wp_P0.v.f_S25.f_A24[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1] path=preserve:P0/S26/S25/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P1/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 1); memcpy(&af_w, &af_wp_P2.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=preserve:P2/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L29, 8); memcpy(&af_w, &af_wp_P3.v.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P3/S32/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A31[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A31[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[0] path=preserve:P3/S32/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A31[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A31[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[1] path=preserve:P3/S32/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A31[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A31[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30[2] path=preserve:P3/S32/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P4/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L34, 8); memcpy(&af_w, &af_wp_P5.v.f_L34, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=preserve:P5/S40/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S36.f_L35, 4); memcpy(&af_w, &af_wp_P5.v.f_S36.f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P5/S40/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A38[0], 8); memcpy(&af_w, &af_wp_P5.v.f_A38[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=preserve:P5/S40/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A38[1], 8); memcpy(&af_w, &af_wp_P5.v.f_A38[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[1] path=preserve:P5/S40/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L39, 2); memcpy(&af_w, &af_wp_P5.v.f_L39, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=preserve:P5/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v, 8); memcpy(&af_w, &af_wp_P6.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=preserve:P6/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 8); memcpy(&af_w, &af_wp_P7.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=preserve:P7/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L43, 2); memcpy(&af_w, &af_wp_P8.v.f_L43, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=preserve:P8/S48/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L44, 8); memcpy(&af_w, &af_wp_P8.v.f_L44, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=preserve:P8/S48/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L45, 4); memcpy(&af_w, &af_wp_P8.v.f_L45, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=preserve:P8/S48/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A47[0], 2); memcpy(&af_w, &af_wp_P8.v.f_A47[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0] path=preserve:P8/S48/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A47[1], 2); memcpy(&af_w, &af_wp_P8.v.f_A47[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1] path=preserve:P8/S48/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_L49, 2); memcpy(&af_w, &af_wp_P9.v.f_L49, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=preserve:P9/S65/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S56.f_L50, 8); memcpy(&af_w, &af_wp_P9.v.f_S56.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=preserve:P9/S65/S56/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S56.f_L51, 8); memcpy(&af_w, &af_wp_P9.v.f_S56.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51 path=preserve:P9/S65/S56/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S56.f_L52, 1); memcpy(&af_w, &af_wp_P9.v.f_S56.f_L52, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52 path=preserve:P9/S65/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S56.f_L53, 4); memcpy(&af_w, &af_wp_P9.v.f_S56.f_L53, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53 path=preserve:P9/S65/S56/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S56.f_A55[0], 2); memcpy(&af_w, &af_wp_P9.v.f_S56.f_A55[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[0] path=preserve:P9/S65/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S56.f_A55[1], 2); memcpy(&af_w, &af_wp_P9.v.f_S56.f_A55[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[1] path=preserve:P9/S65/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S56.f_A55[2], 2); memcpy(&af_w, &af_wp_P9.v.f_S56.f_A55[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[2] path=preserve:P9/S65/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S56.f_A55[3], 2); memcpy(&af_w, &af_wp_P9.v.f_S56.f_A55[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54[3] path=preserve:P9/S65/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S62.f_A58[0], 8); memcpy(&af_w, &af_wp_P9.v.f_S62.f_A58[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57[0] path=preserve:P9/S65/S62/A58[0]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S62.f_L59, 4); memcpy(&af_w, &af_wp_P9.v.f_S62.f_L59, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=preserve:P9/S65/S62/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S62.f_L60, 2); memcpy(&af_w, &af_wp_P9.v.f_S62.f_L60, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=preserve:P9/S65/S62/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S62.f_L61, 4); memcpy(&af_w, &af_wp_P9.v.f_S62.f_L61, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=preserve:P9/S65/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_L63, 4); memcpy(&af_w, &af_wp_P9.v.f_L63, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63 path=preserve:P9/S65/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_L64, 2); memcpy(&af_w, &af_wp_P9.v.f_L64, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L64 path=preserve:P9/S65/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A67[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A67[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66[0] path=preserve:P10/S68/A67[0]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A67[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A67[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66[1] path=preserve:P10/S68/A67[1]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A67[2], 4); memcpy(&af_w, &af_wp_P10.v.f_A67[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66[2] path=preserve:P10/S68/A67[2]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A67[3], 4); memcpy(&af_w, &af_wp_P10.v.f_A67[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66[3] path=preserve:P10/S68/A67[3]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_L69, 8); memcpy(&af_w, &af_wp_P11.v.f_L69, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=preserve:P11/S72/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_L70, 4); memcpy(&af_w, &af_wp_P11.v.f_L70, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L70 path=preserve:P11/S72/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_L71, 8); memcpy(&af_w, &af_wp_P11.v.f_L71, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71 path=preserve:P11/S72/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 8); memcpy(&af_w, &af_exp, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L73 path=RET/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 8); memcpy(&af_w, &af_wl_P0.v.f_L0, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S26/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L1, 8); memcpy(&af_w, &af_wl_P0.v.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P0/S26/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_L2, 2); memcpy(&af_w, &af_wl_P0.v.f_S25.f_L2, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P0/S26/S25/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A4[0], 8); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0] path=P0/S26/S25/S12/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A4[1], 8); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1] path=P0/S26/S25/S12/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A4[2], 8); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A4[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2] path=P0/S26/S25/S12/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A6[0], 1); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P0/S26/S25/S12/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A8[0], 8); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A8[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[0] path=P0/S26/S25/S12/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A8[1], 8); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A8[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[1] path=P0/S26/S25/S12/A8[1]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A8[2], 8); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A8[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[2] path=P0/S26/S25/S12/A8[2]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A8[3], 8); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A8[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[3] path=P0/S26/S25/S12/A8[3]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_A10[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_A10[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=P0/S26/S25/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S12.f_L11, 4); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S12.f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P0/S26/S25/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_L13, 8); memcpy(&af_w, &af_wl_P0.v.f_S25.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P0/S26/S25/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_L14, 4); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S22.f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P0/S26/S25/S22/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A16[0], 1); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S22.f_A16[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[0] path=P0/S26/S25/S22/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A16[1], 1); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S22.f_A16[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[1] path=P0/S26/S25/S22/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A16[2], 1); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S22.f_A16[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[2] path=P0/S26/S25/S22/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A18[0], 1); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S22.f_A18[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0] path=P0/S26/S25/S22/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A20[0], 1); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S22.f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=P0/S26/S25/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_A20[1], 1); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S22.f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=P0/S26/S25/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_S22.f_L21, 1); memcpy(&af_w, &af_wl_P0.v.f_S25.f_S22.f_L21, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P0/S26/S25/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_A24[0], 2); memcpy(&af_w, &af_wl_P0.v.f_S25.f_A24[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0] path=P0/S26/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S25.f_A24[1], 2); memcpy(&af_w, &af_wl_P0.v.f_S25.f_A24[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1] path=P0/S26/S25/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wl_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P1/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 1); memcpy(&af_w, &af_wl_P2.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=P2/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L29, 8); memcpy(&af_w, &af_wl_P3.v.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P3/S32/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A31[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A31[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0] path=P3/S32/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A31[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A31[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[1] path=P3/S32/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A31[2], 4); memcpy(&af_w, &af_wl_P3.v.f_A31[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[2] path=P3/S32/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wl_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P4/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L34, 8); memcpy(&af_w, &af_wl_P5.v.f_L34, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=P5/S40/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S36.f_L35, 4); memcpy(&af_w, &af_wl_P5.v.f_S36.f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P5/S40/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A38[0], 8); memcpy(&af_w, &af_wl_P5.v.f_A38[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=P5/S40/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A38[1], 8); memcpy(&af_w, &af_wl_P5.v.f_A38[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[1] path=P5/S40/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L39, 2); memcpy(&af_w, &af_wl_P5.v.f_L39, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=P5/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 8); memcpy(&af_w, &af_wl_P6.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=P6/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 8); memcpy(&af_w, &af_wl_P7.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=P7/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L43, 2); memcpy(&af_w, &af_wl_P8.v.f_L43, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=P8/S48/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L44, 8); memcpy(&af_w, &af_wl_P8.v.f_L44, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=P8/S48/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L45, 4); memcpy(&af_w, &af_wl_P8.v.f_L45, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=P8/S48/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A47[0], 2); memcpy(&af_w, &af_wl_P8.v.f_A47[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0] path=P8/S48/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A47[1], 2); memcpy(&af_w, &af_wl_P8.v.f_A47[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1] path=P8/S48/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L49, 2); memcpy(&af_w, &af_wl_P9.v.f_L49, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=P9/S65/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_L50, 8); memcpy(&af_w, &af_wl_P9.v.f_S56.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=P9/S65/S56/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_L51, 8); memcpy(&af_w, &af_wl_P9.v.f_S56.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=P9/S65/S56/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_L52, 1); memcpy(&af_w, &af_wl_P9.v.f_S56.f_L52, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=P9/S65/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_L53, 4); memcpy(&af_w, &af_wl_P9.v.f_S56.f_L53, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53 path=P9/S65/S56/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_A55[0], 2); memcpy(&af_w, &af_wl_P9.v.f_S56.f_A55[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=P9/S65/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_A55[1], 2); memcpy(&af_w, &af_wl_P9.v.f_S56.f_A55[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[1] path=P9/S65/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_A55[2], 2); memcpy(&af_w, &af_wl_P9.v.f_S56.f_A55[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[2] path=P9/S65/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S56.f_A55[3], 2); memcpy(&af_w, &af_wl_P9.v.f_S56.f_A55[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[3] path=P9/S65/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S62.f_A58[0], 8); memcpy(&af_w, &af_wl_P9.v.f_S62.f_A58[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[0] path=P9/S65/S62/A58[0]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S62.f_L59, 4); memcpy(&af_w, &af_wl_P9.v.f_S62.f_L59, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=P9/S65/S62/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S62.f_L60, 2); memcpy(&af_w, &af_wl_P9.v.f_S62.f_L60, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=P9/S65/S62/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S62.f_L61, 4); memcpy(&af_w, &af_wl_P9.v.f_S62.f_L61, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=P9/S65/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L63, 4); memcpy(&af_w, &af_wl_P9.v.f_L63, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63 path=P9/S65/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_L64, 2); memcpy(&af_w, &af_wl_P9.v.f_L64, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L64 path=P9/S65/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A67[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A67[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66[0] path=P10/S68/A67[0]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A67[1], 4); memcpy(&af_w, &af_wl_P10.v.f_A67[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66[1] path=P10/S68/A67[1]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A67[2], 4); memcpy(&af_w, &af_wl_P10.v.f_A67[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66[2] path=P10/S68/A67[2]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A67[3], 4); memcpy(&af_w, &af_wl_P10.v.f_A67[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66[3] path=P10/S68/A67[3]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L69, 8); memcpy(&af_w, &af_wl_P11.v.f_L69, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=P11/S72/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L70, 4); memcpy(&af_w, &af_wl_P11.v.f_L70, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L70 path=P11/S72/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L71, 8); memcpy(&af_w, &af_wl_P11.v.f_L71, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71 path=P11/S72/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L0, 8); memcpy(&af_w, &af_wp_P0.v.f_L0, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S26/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L1, 8); memcpy(&af_w, &af_wp_P0.v.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P0/S26/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_L2, 2); memcpy(&af_w, &af_wp_P0.v.f_S25.f_L2, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P0/S26/S25/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A4[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A4[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0] path=preserve-closure:P0/S26/S25/S12/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A4[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A4[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1] path=preserve-closure:P0/S26/S25/S12/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A4[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A4[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2] path=preserve-closure:P0/S26/S25/S12/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A6[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P0/S26/S25/S12/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A8[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A8[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[0] path=preserve-closure:P0/S26/S25/S12/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A8[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A8[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[1] path=preserve-closure:P0/S26/S25/S12/A8[1]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A8[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A8[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[2] path=preserve-closure:P0/S26/S25/S12/A8[2]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A8[3], 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A8[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[3] path=preserve-closure:P0/S26/S25/S12/A8[3]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_A10[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_A10[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=preserve-closure:P0/S26/S25/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S12.f_L11, 4); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S12.f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P0/S26/S25/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_L13, 8); memcpy(&af_w, &af_wp_P0.v.f_S25.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P0/S26/S25/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S22.f_L14, 4); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P0/S26/S25/S22/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S22.f_A16[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A16[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[0] path=preserve-closure:P0/S26/S25/S22/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S22.f_A16[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A16[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[1] path=preserve-closure:P0/S26/S25/S22/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S22.f_A16[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A16[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[2] path=preserve-closure:P0/S26/S25/S22/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S22.f_A18[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A18[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0] path=preserve-closure:P0/S26/S25/S22/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S22.f_A20[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=preserve-closure:P0/S26/S25/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S22.f_A20[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_A20[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=preserve-closure:P0/S26/S25/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_S22.f_L21, 1); memcpy(&af_w, &af_wp_P0.v.f_S25.f_S22.f_L21, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P0/S26/S25/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_A24[0], 2); memcpy(&af_w, &af_wp_P0.v.f_S25.f_A24[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0] path=preserve-closure:P0/S26/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S25.f_A24[1], 2); memcpy(&af_w, &af_wp_P0.v.f_S25.f_A24[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1] path=preserve-closure:P0/S26/S25/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P1/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 1); memcpy(&af_w, &af_wp_P2.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=preserve-closure:P2/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L29, 8); memcpy(&af_w, &af_wp_P3.v.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P3/S32/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A31[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A31[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[0] path=preserve-closure:P3/S32/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A31[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A31[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[1] path=preserve-closure:P3/S32/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A31[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A31[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30[2] path=preserve-closure:P3/S32/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P4/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L34, 8); memcpy(&af_w, &af_wp_P5.v.f_L34, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=preserve-closure:P5/S40/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S36.f_L35, 4); memcpy(&af_w, &af_wp_P5.v.f_S36.f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P5/S40/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A38[0], 8); memcpy(&af_w, &af_wp_P5.v.f_A38[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=preserve-closure:P5/S40/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A38[1], 8); memcpy(&af_w, &af_wp_P5.v.f_A38[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[1] path=preserve-closure:P5/S40/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L39, 2); memcpy(&af_w, &af_wp_P5.v.f_L39, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=preserve-closure:P5/S40/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v, 8); memcpy(&af_w, &af_wp_P6.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=preserve-closure:P6/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 8); memcpy(&af_w, &af_wp_P7.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=preserve-closure:P7/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L43, 2); memcpy(&af_w, &af_wp_P8.v.f_L43, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=preserve-closure:P8/S48/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L44, 8); memcpy(&af_w, &af_wp_P8.v.f_L44, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=preserve-closure:P8/S48/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L45, 4); memcpy(&af_w, &af_wp_P8.v.f_L45, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=preserve-closure:P8/S48/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A47[0], 2); memcpy(&af_w, &af_wp_P8.v.f_A47[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0] path=preserve-closure:P8/S48/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A47[1], 2); memcpy(&af_w, &af_wp_P8.v.f_A47[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1] path=preserve-closure:P8/S48/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_L49, 2); memcpy(&af_w, &af_wp_P9.v.f_L49, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=preserve-closure:P9/S65/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S56.f_L50, 8); memcpy(&af_w, &af_wp_P9.v.f_S56.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=preserve-closure:P9/S65/S56/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S56.f_L51, 8); memcpy(&af_w, &af_wp_P9.v.f_S56.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51 path=preserve-closure:P9/S65/S56/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S56.f_L52, 1); memcpy(&af_w, &af_wp_P9.v.f_S56.f_L52, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52 path=preserve-closure:P9/S65/S56/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S56.f_L53, 4); memcpy(&af_w, &af_wp_P9.v.f_S56.f_L53, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53 path=preserve-closure:P9/S65/S56/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S56.f_A55[0], 2); memcpy(&af_w, &af_wp_P9.v.f_S56.f_A55[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[0] path=preserve-closure:P9/S65/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S56.f_A55[1], 2); memcpy(&af_w, &af_wp_P9.v.f_S56.f_A55[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[1] path=preserve-closure:P9/S65/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S56.f_A55[2], 2); memcpy(&af_w, &af_wp_P9.v.f_S56.f_A55[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[2] path=preserve-closure:P9/S65/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S56.f_A55[3], 2); memcpy(&af_w, &af_wp_P9.v.f_S56.f_A55[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54[3] path=preserve-closure:P9/S65/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S62.f_A58[0], 8); memcpy(&af_w, &af_wp_P9.v.f_S62.f_A58[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57[0] path=preserve-closure:P9/S65/S62/A58[0]/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S62.f_L59, 4); memcpy(&af_w, &af_wp_P9.v.f_S62.f_L59, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=preserve-closure:P9/S65/S62/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S62.f_L60, 2); memcpy(&af_w, &af_wp_P9.v.f_S62.f_L60, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=preserve-closure:P9/S65/S62/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S62.f_L61, 4); memcpy(&af_w, &af_wp_P9.v.f_S62.f_L61, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=preserve-closure:P9/S65/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_L63, 4); memcpy(&af_w, &af_wp_P9.v.f_L63, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63 path=preserve-closure:P9/S65/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_L64, 2); memcpy(&af_w, &af_wp_P9.v.f_L64, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L64 path=preserve-closure:P9/S65/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A67[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A67[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66[0] path=preserve-closure:P10/S68/A67[0]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A67[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A67[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66[1] path=preserve-closure:P10/S68/A67[1]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A67[2], 4); memcpy(&af_w, &af_wp_P10.v.f_A67[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66[2] path=preserve-closure:P10/S68/A67[2]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A67[3], 4); memcpy(&af_w, &af_wp_P10.v.f_A67[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66[3] path=preserve-closure:P10/S68/A67[3]/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_L69, 8); memcpy(&af_w, &af_wp_P11.v.f_L69, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=preserve-closure:P11/S72/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_L70, 4); memcpy(&af_w, &af_wp_P11.v.f_L70, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L70 path=preserve-closure:P11/S72/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_L71, 8); memcpy(&af_w, &af_wp_P11.v.f_L71, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71 path=preserve-closure:P11/S72/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v, 8); memcpy(&af_w, &af_exp, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L73 path=RET/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 8); memcpy(&af_w, &af_rc_cl.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L73 path=cross:RET/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
