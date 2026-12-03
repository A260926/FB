/* AUTO-GENERATED two-direction oracle worker for case r12345-010. */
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

static ffi_type *af_ffi_S6_el[] = {
    &ffi_type_uint64,
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_double,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S6 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S6_el };

static ffi_type *af_ffi_S15_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_double,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S15 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S15_el };

static ffi_type *af_ffi_S27_el[] = {
    &ffi_type_sint8,
    &ffi_type_float,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S27 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S27_el };

static ffi_type *af_ffi_S30_el[] = {
    &ffi_type_uint16,
    &ffi_type_double,
    &af_ffi_S27,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S30 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S30_el };

static ffi_type *af_ffi_S31_el[] = {
    &ffi_type_sint8,
    &af_ffi_S30,
    NULL
};
static ffi_type af_ffi_S31 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S31_el };

static ffi_type *af_ffi_S42_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S42 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S42_el };

static ffi_type *af_ffi_S51_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S51 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S51_el };

static ffi_type *af_ffi_S52_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    &af_ffi_S42,
    &ffi_type_double,
    &af_ffi_S51,
    NULL
};
static ffi_type af_ffi_S52 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S52_el };

static ffi_type *af_ffi_S53_el[] = {
    &ffi_type_float,
    &af_ffi_S52,
    NULL
};
static ffi_type af_ffi_S53 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S53_el };

static ffi_type *af_ffi_S60_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint32,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S60 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S60_el };

static ffi_type *af_ffi_S66_el[] = {
    &ffi_type_uint64,
    &ffi_type_sint8,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S66 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S66_el };

static ffi_type *af_ffi_S77_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S77 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S77_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S6, af_off);
        printf("FL S6 %zu %u\n", (size_t)af_ffi_S6.size, (unsigned)af_ffi_S6.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S6.elements[af_i] != NULL) {
                printf("FO S6 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S6 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S15, af_off);
        printf("FL S15 %zu %u\n", (size_t)af_ffi_S15.size, (unsigned)af_ffi_S15.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S15.elements[af_i] != NULL) {
                printf("FO S15 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S15 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S77, af_off);
        printf("FL S77 %zu %u\n", (size_t)af_ffi_S77.size, (unsigned)af_ffi_S77.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S77.elements[af_i] != NULL) {
                printf("FO S77 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S77 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    af_R_t af_r;
    af_r.f_A68[0] = (uint64_t)((p_P0) + (p_P8.f_L59));
    af_r.f_A68[1] = (uint64_t)((p_P4.f_S30.f_L17) + (3));
    af_r.f_A68[2] = (uint64_t)((p_P10.f_A63[0]) + (3));
    af_r.f_A70[0] = (double)((p_P4.f_S30.f_S27.f_L24) + (p_P4.f_S30.f_S27.f_A26[3]));
    af_r.f_A70[1] = (double)((p_P4.f_S30.f_S27.f_A23[0]) + (p_P3.f_A10[0]));
    af_r.f_L71 = (uint64_t)(p_P4.f_S30.f_S27.f_L24);
    af_r.f_L72 = (double)((p_P1.f_L2) + (1));
    af_r.f_A74[0] = (float)((p_P3.f_L8) + (p_P4.f_L16));
    af_r.f_A74[1] = (float)(p_P3.f_A10[0]);
    af_r.f_A76[0] = (int32_t)(p_P3.f_L13);
    af_r.f_A76[1] = (int32_t)((p_P8.f_A57[2]) + (1));
    af_r.f_A76[2] = (int32_t)(p_P8.f_A57[0]);
    af_r.f_A76[3] = (int32_t)((p_P10.f_A63[0]) + (1));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_L1, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_L2, &af_b, 1); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_L3, &af_b, 2); }
    { uint64_t af_b = 0x4004000000000000ULL; memcpy(&(*dst).f_L4, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_L5, &af_b, 1); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x4040200000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L8, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A10[0], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A10[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A12[0], &af_b, 4); }
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_L13, &af_b, 8); }
    { uint64_t af_b = 0x0000000042c80000ULL; memcpy(&(*dst).f_L14, &af_b, 4); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_L16, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_S30.f_L17, &af_b, 2); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_S30.f_L18, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S30.f_S27.f_A20[0], &af_b, 1); }
    { uint64_t af_b = 0x000000003e800000ULL; memcpy(&(*dst).f_S30.f_S27.f_L21, &af_b, 4); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_S30.f_S27.f_A23[0], &af_b, 8); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_S30.f_S27.f_A23[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S30.f_S27.f_L24, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S30.f_S27.f_A26[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S30.f_S27.f_A26[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S30.f_S27.f_A26[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_S30.f_S27.f_A26[3], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S30.f_A29[0], &af_b, 2); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_A33[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003e800000ULL; memcpy(&(*dst).f_S52.f_A35[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S52.f_L36, &af_b, 1); }
    { uint64_t af_b = 0x0000000044800000ULL; memcpy(&(*dst).f_S52.f_S42.f_A38[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_S52.f_S42.f_A38[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S52.f_S42.f_L39, &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S52.f_S42.f_A41[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S52.f_S42.f_A41[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S52.f_S42.f_A41[2], &af_b, 2); }
    { uint64_t af_b = 0x4059000000000000ULL; memcpy(&(*dst).f_S52.f_A44[0], &af_b, 8); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S52.f_S51.f_L45, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S52.f_S51.f_A47[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S52.f_S51.f_A49[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S52.f_S51.f_L50, &af_b, 4); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_A57[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_A57[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A57[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A57[3], &af_b, 1); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_L58, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L59, &af_b, 2); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A63[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L64, &af_b, 1); }
    { uint64_t af_b = 0x0000000042800000ULL; memcpy(&(*dst).f_L65, &af_b, 4); }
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
    printf("AFCASE r12345-010\n");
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
    af_argtypes[0] = &ffi_type_sint8;
    af_argtypes[1] = &af_ffi_S6;
    af_argtypes[2] = &ffi_type_double;
    af_argtypes[3] = &af_ffi_S15;
    af_argtypes[4] = &af_ffi_S31;
    af_argtypes[5] = &af_ffi_S53;
    af_argtypes[6] = &ffi_type_sint32;
    af_argtypes[7] = &ffi_type_float;
    af_argtypes[8] = &af_ffi_S60;
    af_argtypes[9] = &ffi_type_sint8;
    af_argtypes[10] = &af_ffi_S66;
    af_argtypes[11] = NULL;
    ffi_type *af_rtype = &af_ffi_S77;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A68[0], 8); memcpy(&af_w, &af_exp.f_A68[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L67[0] path=RET/S77/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A68[1], 8); memcpy(&af_w, &af_exp.f_A68[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L67[1] path=RET/S77/A68[1]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A68[2], 8); memcpy(&af_w, &af_exp.f_A68[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L67[2] path=RET/S77/A68[2]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A70[0], 8); memcpy(&af_w, &af_exp.f_A70[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L69[0] path=RET/S77/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A70[1], 8); memcpy(&af_w, &af_exp.f_A70[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L69[1] path=RET/S77/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L71, 8); memcpy(&af_w, &af_exp.f_L71, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L71 path=RET/S77/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L72, 8); memcpy(&af_w, &af_exp.f_L72, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L72 path=RET/S77/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A74[0], 4); memcpy(&af_w, &af_exp.f_A74[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L73[0] path=RET/S77/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A74[1], 4); memcpy(&af_w, &af_exp.f_A74[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L73[1] path=RET/S77/A74[1]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A76[0], 4); memcpy(&af_w, &af_exp.f_A76[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L75[0] path=RET/S77/A76[0]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A76[1], 4); memcpy(&af_w, &af_exp.f_A76[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L75[1] path=RET/S77/A76[1]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A76[2], 4); memcpy(&af_w, &af_exp.f_A76[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L75[2] path=RET/S77/A76[2]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A76[3], 4); memcpy(&af_w, &af_exp.f_A76[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L75[3] path=RET/S77/A76[3]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 1); memcpy(&af_w, &af_wc_P0.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 8); memcpy(&af_w, &af_wc_P1.v.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/S6/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L2, 1); memcpy(&af_w, &af_wc_P1.v.f_L2, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P1/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L3, 2); memcpy(&af_w, &af_wc_P1.v.f_L3, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P1/S6/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L4, 8); memcpy(&af_w, &af_wc_P1.v.f_L4, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P1/S6/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L5, 1); memcpy(&af_w, &af_wc_P1.v.f_L5, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P1/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 8); memcpy(&af_w, &af_wc_P2.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P2/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L8, 1); memcpy(&af_w, &af_wc_P3.v.f_L8, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P3/S15/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A10[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A10[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=P3/S15/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A10[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A10[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=P3/S15/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A12[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A12[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=P3/S15/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L13, 8); memcpy(&af_w, &af_wc_P3.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P3/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L14, 4); memcpy(&af_w, &af_wc_P3.v.f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P3/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L16, 1); memcpy(&af_w, &af_wc_P4.v.f_L16, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P4/S31/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_L17, 2); memcpy(&af_w, &af_wc_P4.v.f_S30.f_L17, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P4/S31/S30/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_L18, 8); memcpy(&af_w, &af_wc_P4.v.f_S30.f_L18, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=P4/S31/S30/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A20[0], 1); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=P4/S31/S30/S27/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_L21, 4); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_L21, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P4/S31/S30/S27/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A23[0], 8); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_A23[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=P4/S31/S30/S27/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A23[1], 8); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_A23[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[1] path=P4/S31/S30/S27/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_L24, 1); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_L24, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=P4/S31/S30/S27/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A26[0], 8); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_A26[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[0] path=P4/S31/S30/S27/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A26[1], 8); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_A26[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[1] path=P4/S31/S30/S27/A26[1]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A26[2], 8); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_A26[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[2] path=P4/S31/S30/S27/A26[2]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A26[3], 8); memcpy(&af_w, &af_wc_P4.v.f_S30.f_S27.f_A26[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[3] path=P4/S31/S30/S27/A26[3]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_A29[0], 2); memcpy(&af_w, &af_wc_P4.v.f_S30.f_A29[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=P4/S31/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A33[0], 4); memcpy(&af_w, &af_wc_P5.v.f_A33[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0] path=P5/S53/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_A35[0], 4); memcpy(&af_w, &af_wc_P5.v.f_S52.f_A35[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0] path=P5/S53/S52/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_L36, 1); memcpy(&af_w, &af_wc_P5.v.f_S52.f_L36, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36 path=P5/S53/S52/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A38[0], 4); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S42.f_A38[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=P5/S53/S52/S42/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A38[1], 4); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S42.f_A38[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[1] path=P5/S53/S52/S42/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_L39, 2); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S42.f_L39, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=P5/S53/S52/S42/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A41[0], 2); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S42.f_A41[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=P5/S53/S52/S42/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A41[1], 2); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S42.f_A41[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[1] path=P5/S53/S52/S42/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A41[2], 2); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S42.f_A41[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[2] path=P5/S53/S52/S42/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_A44[0], 8); memcpy(&af_w, &af_wc_P5.v.f_S52.f_A44[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=P5/S53/S52/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S51.f_L45, 2); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S51.f_L45, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=P5/S53/S52/S51/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S51.f_A47[0], 2); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S51.f_A47[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0] path=P5/S53/S52/S51/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S51.f_A49[0], 8); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S51.f_A49[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0] path=P5/S53/S52/S51/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S51.f_L50, 4); memcpy(&af_w, &af_wc_P5.v.f_S52.f_S51.f_L50, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=P5/S53/S52/S51/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 4); memcpy(&af_w, &af_wc_P6.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54 path=P6/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 4); memcpy(&af_w, &af_wc_P7.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55 path=P7/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A57[0], 1); memcpy(&af_w, &af_wc_P8.v.f_A57[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[0] path=P8/S60/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A57[1], 1); memcpy(&af_w, &af_wc_P8.v.f_A57[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[1] path=P8/S60/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A57[2], 1); memcpy(&af_w, &af_wc_P8.v.f_A57[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[2] path=P8/S60/A57[2]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A57[3], 1); memcpy(&af_w, &af_wc_P8.v.f_A57[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[3] path=P8/S60/A57[3]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L58, 4); memcpy(&af_w, &af_wc_P8.v.f_L58, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=P8/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L59, 2); memcpy(&af_w, &af_wc_P8.v.f_L59, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=P8/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 1); memcpy(&af_w, &af_wc_P9.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=P9/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A63[0], 8); memcpy(&af_w, &af_wc_P10.v.f_A63[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[0] path=P10/S66/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L64, 1); memcpy(&af_w, &af_wc_P10.v.f_L64, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L64 path=P10/S66/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L65, 4); memcpy(&af_w, &af_wc_P10.v.f_L65, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65 path=P10/S66/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 1); memcpy(&af_w, &af_wp_P0.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L1, 8); memcpy(&af_w, &af_wp_P1.v.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/S6/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L2, 1); memcpy(&af_w, &af_wp_P1.v.f_L2, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P1/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L3, 2); memcpy(&af_w, &af_wp_P1.v.f_L3, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P1/S6/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L4, 8); memcpy(&af_w, &af_wp_P1.v.f_L4, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P1/S6/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L5, 1); memcpy(&af_w, &af_wp_P1.v.f_L5, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P1/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 8); memcpy(&af_w, &af_wp_P2.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P2/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L8, 1); memcpy(&af_w, &af_wp_P3.v.f_L8, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P3/S15/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A10[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A10[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=preserve:P3/S15/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A10[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A10[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=preserve:P3/S15/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A12[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A12[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=preserve:P3/S15/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L13, 8); memcpy(&af_w, &af_wp_P3.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P3/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L14, 4); memcpy(&af_w, &af_wp_P3.v.f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P3/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L16, 1); memcpy(&af_w, &af_wp_P4.v.f_L16, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P4/S31/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_L17, 2); memcpy(&af_w, &af_wp_P4.v.f_S30.f_L17, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P4/S31/S30/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_L18, 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_L18, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=preserve:P4/S31/S30/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_A20[0], 1); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A20[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=preserve:P4/S31/S30/S27/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_L21, 4); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_L21, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P4/S31/S30/S27/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_A23[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A23[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=preserve:P4/S31/S30/S27/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_A23[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A23[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[1] path=preserve:P4/S31/S30/S27/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_L24, 1); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_L24, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=preserve:P4/S31/S30/S27/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_A26[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A26[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[0] path=preserve:P4/S31/S30/S27/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_A26[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A26[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[1] path=preserve:P4/S31/S30/S27/A26[1]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_A26[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A26[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[2] path=preserve:P4/S31/S30/S27/A26[2]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_S27.f_A26[3], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A26[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[3] path=preserve:P4/S31/S30/S27/A26[3]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S30.f_A29[0], 2); memcpy(&af_w, &af_wp_P4.v.f_S30.f_A29[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=preserve:P4/S31/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A33[0], 4); memcpy(&af_w, &af_wp_P5.v.f_A33[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32[0] path=preserve:P5/S53/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_A35[0], 4); memcpy(&af_w, &af_wp_P5.v.f_S52.f_A35[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0] path=preserve:P5/S53/S52/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_L36, 1); memcpy(&af_w, &af_wp_P5.v.f_S52.f_L36, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36 path=preserve:P5/S53/S52/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S42.f_A38[0], 4); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A38[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0] path=preserve:P5/S53/S52/S42/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S42.f_A38[1], 4); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A38[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[1] path=preserve:P5/S53/S52/S42/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S42.f_L39, 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_L39, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39 path=preserve:P5/S53/S52/S42/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S42.f_A41[0], 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A41[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=preserve:P5/S53/S52/S42/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S42.f_A41[1], 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A41[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[1] path=preserve:P5/S53/S52/S42/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S42.f_A41[2], 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A41[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[2] path=preserve:P5/S53/S52/S42/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_A44[0], 8); memcpy(&af_w, &af_wp_P5.v.f_S52.f_A44[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=preserve:P5/S53/S52/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S51.f_L45, 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S51.f_L45, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=preserve:P5/S53/S52/S51/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S51.f_A47[0], 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S51.f_A47[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0] path=preserve:P5/S53/S52/S51/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S51.f_A49[0], 8); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S51.f_A49[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48[0] path=preserve:P5/S53/S52/S51/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_S52.f_S51.f_L50, 4); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S51.f_L50, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=preserve:P5/S53/S52/S51/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v, 4); memcpy(&af_w, &af_wp_P6.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L54 path=preserve:P6/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 4); memcpy(&af_w, &af_wp_P7.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55 path=preserve:P7/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A57[0], 1); memcpy(&af_w, &af_wp_P8.v.f_A57[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[0] path=preserve:P8/S60/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A57[1], 1); memcpy(&af_w, &af_wp_P8.v.f_A57[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[1] path=preserve:P8/S60/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A57[2], 1); memcpy(&af_w, &af_wp_P8.v.f_A57[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[2] path=preserve:P8/S60/A57[2]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A57[3], 1); memcpy(&af_w, &af_wp_P8.v.f_A57[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[3] path=preserve:P8/S60/A57[3]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L58, 4); memcpy(&af_w, &af_wp_P8.v.f_L58, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=preserve:P8/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L59, 2); memcpy(&af_w, &af_wp_P8.v.f_L59, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=preserve:P8/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v, 1); memcpy(&af_w, &af_wp_P9.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=preserve:P9/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A63[0], 8); memcpy(&af_w, &af_wp_P10.v.f_A63[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62[0] path=preserve:P10/S66/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L64, 1); memcpy(&af_w, &af_wp_P10.v.f_L64, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L64 path=preserve:P10/S66/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L65, 4); memcpy(&af_w, &af_wp_P10.v.f_L65, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65 path=preserve:P10/S66/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A68[0], 8); memcpy(&af_w, &af_exp.f_A68[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L67[0] path=RET/S77/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A68[1], 8); memcpy(&af_w, &af_exp.f_A68[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L67[1] path=RET/S77/A68[1]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A68[2], 8); memcpy(&af_w, &af_exp.f_A68[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L67[2] path=RET/S77/A68[2]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[0], 8); memcpy(&af_w, &af_exp.f_A70[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L69[0] path=RET/S77/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[1], 8); memcpy(&af_w, &af_exp.f_A70[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L69[1] path=RET/S77/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L71, 8); memcpy(&af_w, &af_exp.f_L71, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L71 path=RET/S77/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L72, 8); memcpy(&af_w, &af_exp.f_L72, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L72 path=RET/S77/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A74[0], 4); memcpy(&af_w, &af_exp.f_A74[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L73[0] path=RET/S77/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A74[1], 4); memcpy(&af_w, &af_exp.f_A74[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L73[1] path=RET/S77/A74[1]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A76[0], 4); memcpy(&af_w, &af_exp.f_A76[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L75[0] path=RET/S77/A76[0]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A76[1], 4); memcpy(&af_w, &af_exp.f_A76[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L75[1] path=RET/S77/A76[1]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A76[2], 4); memcpy(&af_w, &af_exp.f_A76[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L75[2] path=RET/S77/A76[2]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A76[3], 4); memcpy(&af_w, &af_exp.f_A76[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L75[3] path=RET/S77/A76[3]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 1); memcpy(&af_w, &af_wl_P0.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 8); memcpy(&af_w, &af_wl_P1.v.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/S6/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L2, 1); memcpy(&af_w, &af_wl_P1.v.f_L2, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P1/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L3, 2); memcpy(&af_w, &af_wl_P1.v.f_L3, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P1/S6/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L4, 8); memcpy(&af_w, &af_wl_P1.v.f_L4, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P1/S6/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L5, 1); memcpy(&af_w, &af_wl_P1.v.f_L5, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P1/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 8); memcpy(&af_w, &af_wl_P2.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P2/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L8, 1); memcpy(&af_w, &af_wl_P3.v.f_L8, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P3/S15/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A10[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A10[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=P3/S15/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A10[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A10[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=P3/S15/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A12[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A12[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=P3/S15/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L13, 8); memcpy(&af_w, &af_wl_P3.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P3/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L14, 4); memcpy(&af_w, &af_wl_P3.v.f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P3/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L16, 1); memcpy(&af_w, &af_wl_P4.v.f_L16, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P4/S31/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_L17, 2); memcpy(&af_w, &af_wl_P4.v.f_S30.f_L17, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P4/S31/S30/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_L18, 8); memcpy(&af_w, &af_wl_P4.v.f_S30.f_L18, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=P4/S31/S30/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A20[0], 1); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=P4/S31/S30/S27/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_L21, 4); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_L21, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P4/S31/S30/S27/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A23[0], 8); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_A23[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=P4/S31/S30/S27/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A23[1], 8); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_A23[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[1] path=P4/S31/S30/S27/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_L24, 1); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_L24, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=P4/S31/S30/S27/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A26[0], 8); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_A26[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[0] path=P4/S31/S30/S27/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A26[1], 8); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_A26[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[1] path=P4/S31/S30/S27/A26[1]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A26[2], 8); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_A26[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[2] path=P4/S31/S30/S27/A26[2]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_S27.f_A26[3], 8); memcpy(&af_w, &af_wl_P4.v.f_S30.f_S27.f_A26[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[3] path=P4/S31/S30/S27/A26[3]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S30.f_A29[0], 2); memcpy(&af_w, &af_wl_P4.v.f_S30.f_A29[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=P4/S31/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A33[0], 4); memcpy(&af_w, &af_wl_P5.v.f_A33[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0] path=P5/S53/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_A35[0], 4); memcpy(&af_w, &af_wl_P5.v.f_S52.f_A35[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0] path=P5/S53/S52/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_L36, 1); memcpy(&af_w, &af_wl_P5.v.f_S52.f_L36, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36 path=P5/S53/S52/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A38[0], 4); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S42.f_A38[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=P5/S53/S52/S42/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A38[1], 4); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S42.f_A38[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[1] path=P5/S53/S52/S42/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_L39, 2); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S42.f_L39, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=P5/S53/S52/S42/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A41[0], 2); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S42.f_A41[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=P5/S53/S52/S42/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A41[1], 2); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S42.f_A41[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[1] path=P5/S53/S52/S42/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S42.f_A41[2], 2); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S42.f_A41[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[2] path=P5/S53/S52/S42/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_A44[0], 8); memcpy(&af_w, &af_wl_P5.v.f_S52.f_A44[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=P5/S53/S52/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S51.f_L45, 2); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S51.f_L45, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=P5/S53/S52/S51/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S51.f_A47[0], 2); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S51.f_A47[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0] path=P5/S53/S52/S51/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S51.f_A49[0], 8); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S51.f_A49[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0] path=P5/S53/S52/S51/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_S52.f_S51.f_L50, 4); memcpy(&af_w, &af_wl_P5.v.f_S52.f_S51.f_L50, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=P5/S53/S52/S51/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 4); memcpy(&af_w, &af_wl_P6.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54 path=P6/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 4); memcpy(&af_w, &af_wl_P7.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55 path=P7/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A57[0], 1); memcpy(&af_w, &af_wl_P8.v.f_A57[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[0] path=P8/S60/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A57[1], 1); memcpy(&af_w, &af_wl_P8.v.f_A57[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[1] path=P8/S60/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A57[2], 1); memcpy(&af_w, &af_wl_P8.v.f_A57[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[2] path=P8/S60/A57[2]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A57[3], 1); memcpy(&af_w, &af_wl_P8.v.f_A57[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[3] path=P8/S60/A57[3]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L58, 4); memcpy(&af_w, &af_wl_P8.v.f_L58, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=P8/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L59, 2); memcpy(&af_w, &af_wl_P8.v.f_L59, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=P8/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 1); memcpy(&af_w, &af_wl_P9.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=P9/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A63[0], 8); memcpy(&af_w, &af_wl_P10.v.f_A63[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[0] path=P10/S66/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L64, 1); memcpy(&af_w, &af_wl_P10.v.f_L64, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L64 path=P10/S66/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L65, 4); memcpy(&af_w, &af_wl_P10.v.f_L65, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65 path=P10/S66/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 1); memcpy(&af_w, &af_wp_P0.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L1, 8); memcpy(&af_w, &af_wp_P1.v.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/S6/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L2, 1); memcpy(&af_w, &af_wp_P1.v.f_L2, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P1/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L3, 2); memcpy(&af_w, &af_wp_P1.v.f_L3, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P1/S6/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L4, 8); memcpy(&af_w, &af_wp_P1.v.f_L4, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P1/S6/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L5, 1); memcpy(&af_w, &af_wp_P1.v.f_L5, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P1/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 8); memcpy(&af_w, &af_wp_P2.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P2/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L8, 1); memcpy(&af_w, &af_wp_P3.v.f_L8, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P3/S15/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A10[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A10[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=preserve-closure:P3/S15/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A10[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A10[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=preserve-closure:P3/S15/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A12[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A12[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=preserve-closure:P3/S15/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L13, 8); memcpy(&af_w, &af_wp_P3.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P3/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L14, 4); memcpy(&af_w, &af_wp_P3.v.f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P3/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L16, 1); memcpy(&af_w, &af_wp_P4.v.f_L16, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P4/S31/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_L17, 2); memcpy(&af_w, &af_wp_P4.v.f_S30.f_L17, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P4/S31/S30/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_L18, 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_L18, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=preserve-closure:P4/S31/S30/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_A20[0], 1); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A20[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=preserve-closure:P4/S31/S30/S27/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_L21, 4); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_L21, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P4/S31/S30/S27/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_A23[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A23[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=preserve-closure:P4/S31/S30/S27/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_A23[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A23[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[1] path=preserve-closure:P4/S31/S30/S27/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_L24, 1); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_L24, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=preserve-closure:P4/S31/S30/S27/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_A26[0], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A26[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[0] path=preserve-closure:P4/S31/S30/S27/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_A26[1], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A26[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[1] path=preserve-closure:P4/S31/S30/S27/A26[1]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_A26[2], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A26[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[2] path=preserve-closure:P4/S31/S30/S27/A26[2]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_S27.f_A26[3], 8); memcpy(&af_w, &af_wp_P4.v.f_S30.f_S27.f_A26[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[3] path=preserve-closure:P4/S31/S30/S27/A26[3]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S30.f_A29[0], 2); memcpy(&af_w, &af_wp_P4.v.f_S30.f_A29[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=preserve-closure:P4/S31/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A33[0], 4); memcpy(&af_w, &af_wp_P5.v.f_A33[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32[0] path=preserve-closure:P5/S53/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_A35[0], 4); memcpy(&af_w, &af_wp_P5.v.f_S52.f_A35[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0] path=preserve-closure:P5/S53/S52/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_L36, 1); memcpy(&af_w, &af_wp_P5.v.f_S52.f_L36, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36 path=preserve-closure:P5/S53/S52/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S42.f_A38[0], 4); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A38[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0] path=preserve-closure:P5/S53/S52/S42/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S42.f_A38[1], 4); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A38[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[1] path=preserve-closure:P5/S53/S52/S42/A38[1]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S42.f_L39, 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_L39, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39 path=preserve-closure:P5/S53/S52/S42/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S42.f_A41[0], 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A41[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=preserve-closure:P5/S53/S52/S42/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S42.f_A41[1], 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A41[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[1] path=preserve-closure:P5/S53/S52/S42/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S42.f_A41[2], 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S42.f_A41[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[2] path=preserve-closure:P5/S53/S52/S42/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_A44[0], 8); memcpy(&af_w, &af_wp_P5.v.f_S52.f_A44[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=preserve-closure:P5/S53/S52/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S51.f_L45, 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S51.f_L45, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=preserve-closure:P5/S53/S52/S51/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S51.f_A47[0], 2); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S51.f_A47[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0] path=preserve-closure:P5/S53/S52/S51/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S51.f_A49[0], 8); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S51.f_A49[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48[0] path=preserve-closure:P5/S53/S52/S51/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_S52.f_S51.f_L50, 4); memcpy(&af_w, &af_wp_P5.v.f_S52.f_S51.f_L50, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=preserve-closure:P5/S53/S52/S51/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v, 4); memcpy(&af_w, &af_wp_P6.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L54 path=preserve-closure:P6/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 4); memcpy(&af_w, &af_wp_P7.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55 path=preserve-closure:P7/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A57[0], 1); memcpy(&af_w, &af_wp_P8.v.f_A57[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[0] path=preserve-closure:P8/S60/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A57[1], 1); memcpy(&af_w, &af_wp_P8.v.f_A57[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[1] path=preserve-closure:P8/S60/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A57[2], 1); memcpy(&af_w, &af_wp_P8.v.f_A57[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[2] path=preserve-closure:P8/S60/A57[2]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A57[3], 1); memcpy(&af_w, &af_wp_P8.v.f_A57[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[3] path=preserve-closure:P8/S60/A57[3]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L58, 4); memcpy(&af_w, &af_wp_P8.v.f_L58, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=preserve-closure:P8/S60/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L59, 2); memcpy(&af_w, &af_wp_P8.v.f_L59, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=preserve-closure:P8/S60/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v, 1); memcpy(&af_w, &af_wp_P9.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=preserve-closure:P9/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A63[0], 8); memcpy(&af_w, &af_wp_P10.v.f_A63[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62[0] path=preserve-closure:P10/S66/A63[0]/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L64, 1); memcpy(&af_w, &af_wp_P10.v.f_L64, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L64 path=preserve-closure:P10/S66/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L65, 4); memcpy(&af_w, &af_wp_P10.v.f_L65, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65 path=preserve-closure:P10/S66/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A68[0], 8); memcpy(&af_w, &af_exp.f_A68[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L67[0] path=RET/S77/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A68[1], 8); memcpy(&af_w, &af_exp.f_A68[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L67[1] path=RET/S77/A68[1]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A68[2], 8); memcpy(&af_w, &af_exp.f_A68[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L67[2] path=RET/S77/A68[2]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A70[0], 8); memcpy(&af_w, &af_exp.f_A70[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L69[0] path=RET/S77/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A70[1], 8); memcpy(&af_w, &af_exp.f_A70[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L69[1] path=RET/S77/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L71, 8); memcpy(&af_w, &af_exp.f_L71, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L71 path=RET/S77/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L72, 8); memcpy(&af_w, &af_exp.f_L72, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L72 path=RET/S77/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A74[0], 4); memcpy(&af_w, &af_exp.f_A74[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L73[0] path=RET/S77/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A74[1], 4); memcpy(&af_w, &af_exp.f_A74[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L73[1] path=RET/S77/A74[1]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A76[0], 4); memcpy(&af_w, &af_exp.f_A76[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L75[0] path=RET/S77/A76[0]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A76[1], 4); memcpy(&af_w, &af_exp.f_A76[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L75[1] path=RET/S77/A76[1]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A76[2], 4); memcpy(&af_w, &af_exp.f_A76[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L75[2] path=RET/S77/A76[2]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A76[3], 4); memcpy(&af_w, &af_exp.f_A76[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L75[3] path=RET/S77/A76[3]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A68[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A68[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L67[0] path=cross:RET/S77/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A68[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A68[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L67[1] path=cross:RET/S77/A68[1]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A68[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A68[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L67[2] path=cross:RET/S77/A68[2]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A70[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L69[0] path=cross:RET/S77/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A70[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A70[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L69[1] path=cross:RET/S77/A70[1]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L71, 8); memcpy(&af_w, &af_rc_cl.v.f_L71, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L71 path=cross:RET/S77/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L72, 8); memcpy(&af_w, &af_rc_cl.v.f_L72, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L72 path=cross:RET/S77/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A74[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A74[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L73[0] path=cross:RET/S77/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A74[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A74[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L73[1] path=cross:RET/S77/A74[1]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A76[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A76[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L75[0] path=cross:RET/S77/A76[0]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A76[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A76[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L75[1] path=cross:RET/S77/A76[1]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A76[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A76[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L75[2] path=cross:RET/S77/A76[2]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A76[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A76[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L75[3] path=cross:RET/S77/A76[3]/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
