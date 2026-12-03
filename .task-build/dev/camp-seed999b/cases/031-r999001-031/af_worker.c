/* AUTO-GENERATED two-direction oracle worker for case r999001-031. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;
extern af_arg_P2_t af_obs_P2;
extern af_arg_P3_t af_obs_P3;
extern af_arg_P4_t af_obs_P4;
extern af_arg_P5_t af_obs_P5;
extern af_arg_P6_t af_obs_P6;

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

static ffi_type *af_ffi_S2_el[] = {
    &ffi_type_double,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S2 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S2_el };

static ffi_type *af_ffi_S11_el[] = {
    &ffi_type_double,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S11 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S11_el };

static ffi_type *af_ffi_S19_el[] = {
    &ffi_type_uint64,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S19 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S19_el };

static ffi_type *af_ffi_S22_el[] = {
    &ffi_type_sint32,
    &af_ffi_S11,
    &ffi_type_uint16,
    &af_ffi_S19,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S22 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S22_el };

static ffi_type *af_ffi_S23_el[] = {
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &af_ffi_S22,
    NULL
};
static ffi_type af_ffi_S23 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S23_el };

static ffi_type *af_ffi_S31_el[] = {
    &ffi_type_sint8,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S31 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S31_el };

static ffi_type *af_ffi_S37_el[] = {
    &ffi_type_sint32,
    &ffi_type_uint64,
    &af_ffi_S31,
    &af_ffi_S31,
    &af_ffi_S31,
    &af_ffi_S31,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S37 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S37_el };

static ffi_type *af_ffi_S39_el[] = {
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S39 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S39_el };

static ffi_type *af_ffi_S43_el[] = {
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S43 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S43_el };

static ffi_type *af_ffi_S50_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S50 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S50_el };

static ffi_type *af_ffi_S52_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_float,
    &ffi_type_float,
    &af_ffi_S50,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S52 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S52_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S2, af_off);
        printf("FL S2 %zu %u\n", (size_t)af_ffi_S2.size, (unsigned)af_ffi_S2.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S2.elements[af_i] != NULL) {
                printf("FO S2 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S2 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    af_R_t af_r;
    af_r.f_A45[0] = (int8_t)((p_P2.f_S22.f_S19.f_A15[1]) + (1));
    af_r.f_A45[1] = (int8_t)((p_P2.f_L4) + (p_P4.f_A32[0].f_A30[0]));
    af_r.f_A45[2] = (int8_t)(p_P4.f_A32[3].f_A30[0]);
    af_r.f_L46 = (float)((p_P5.f_L38) + (p_P4.f_A32[3].f_A30[2]));
    af_r.f_L47 = (float)(p_P0.f_L0);
    af_r.f_S50.f_L48 = (int32_t)(p_P4.f_L25);
    af_r.f_S50.f_L49 = (int8_t)((p_P3) + (p_P2.f_S22.f_S19.f_A15[0]));
    af_r.f_L51 = (uint16_t)(p_P4.f_A32[1].f_A30[1]);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_L0, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L1, &af_b, 1); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L4, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L5, &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L6, &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_L7, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S22.f_L8, &af_b, 4); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_S22.f_S11.f_L9, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S22.f_S11.f_L10, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S22.f_L12, &af_b, 2); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S22.f_S19.f_L13, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_S22.f_S19.f_A15[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S22.f_S19.f_A15[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S22.f_S19.f_A15[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S22.f_S19.f_A15[3], &af_b, 1); }
    { uint64_t af_b = 0xbfe0000000000000ULL; memcpy(&(*dst).f_S22.f_S19.f_L16, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S22.f_S19.f_A18[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S22.f_S19.f_A18[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_S22.f_S19.f_A18[2], &af_b, 1); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_S22.f_A21[0], &af_b, 8); }
    { uint64_t af_b = 0xbfe0000000000000ULL; memcpy(&(*dst).f_S22.f_A21[1], &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L25, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L26, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A32[0].f_A28[0], &af_b, 1); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_A32[0].f_A30[0], &af_b, 8); }
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_A32[0].f_A30[1], &af_b, 8); }
    { uint64_t af_b = 0xc000000000000000ULL; memcpy(&(*dst).f_A32[0].f_A30[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A32[1].f_A28[0], &af_b, 1); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_A32[1].f_A30[0], &af_b, 8); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_A32[1].f_A30[1], &af_b, 8); }
    { uint64_t af_b = 0x403fa00000000000ULL; memcpy(&(*dst).f_A32[1].f_A30[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A32[2].f_A28[0], &af_b, 1); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_A32[2].f_A30[0], &af_b, 8); }
    { uint64_t af_b = 0x4070000000000000ULL; memcpy(&(*dst).f_A32[2].f_A30[1], &af_b, 8); }
    { uint64_t af_b = 0x4040000000000000ULL; memcpy(&(*dst).f_A32[2].f_A30[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A32[3].f_A28[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A32[3].f_A30[0], &af_b, 8); }
    { uint64_t af_b = 0xc000000000000000ULL; memcpy(&(*dst).f_A32[3].f_A30[1], &af_b, 8); }
    { uint64_t af_b = 0x4020000000000000ULL; memcpy(&(*dst).f_A32[3].f_A30[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_A34[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A34[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000042800000ULL; memcpy(&(*dst).f_A34[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A36[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A36[1], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A36[2], &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L38, &af_b, 1); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_L40, &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_L41, &af_b, 4); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L42, &af_b, 1); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6);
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
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    memcpy(&l_P2, args[2], sizeof(l_P2));
    memcpy(&l_P3, args[3], sizeof(l_P3));
    memcpy(&l_P4, args[4], sizeof(l_P4));
    memcpy(&l_P5, args[5], sizeof(l_P5));
    memcpy(&l_P6, args[6], sizeof(l_P6));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4, l_P5, l_P6);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r999001-031\n");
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
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_S2;
    af_argtypes[1] = &ffi_type_uint64;
    af_argtypes[2] = &af_ffi_S23;
    af_argtypes[3] = &ffi_type_sint8;
    af_argtypes[4] = &af_ffi_S37;
    af_argtypes[5] = &af_ffi_S39;
    af_argtypes[6] = &af_ffi_S43;
    af_argtypes[7] = NULL;
    ffi_type *af_rtype = &af_ffi_S52;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 7, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_vals[2] = &af_wc_P2.v;
    af_vals[3] = &af_wc_P3.v;
    af_vals[4] = &af_wc_P4.v;
    af_vals[5] = &af_wc_P5.v;
    af_vals[6] = &af_wc_P6.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A45[0], 1); memcpy(&af_w, &af_exp.f_A45[0], 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L44[0] path=RET/S52/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A45[1], 1); memcpy(&af_w, &af_exp.f_A45[1], 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L44[1] path=RET/S52/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A45[2], 1); memcpy(&af_w, &af_exp.f_A45[2], 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L44[2] path=RET/S52/A45[2]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L46, 4); memcpy(&af_w, &af_exp.f_L46, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L46 path=RET/S52/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L47, 4); memcpy(&af_w, &af_exp.f_L47, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L47 path=RET/S52/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_S50.f_L48, 4); memcpy(&af_w, &af_exp.f_S50.f_L48, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L48 path=RET/S52/S50/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_S50.f_L49, 1); memcpy(&af_w, &af_exp.f_S50.f_L49, 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L49 path=RET/S52/S50/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L51, 2); memcpy(&af_w, &af_exp.f_L51, 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L51 path=RET/S52/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 8); memcpy(&af_w, &af_wc_P0.v.f_L0, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S2/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L1, 1); memcpy(&af_w, &af_wc_P0.v.f_L1, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P0/S2/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wc_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P1/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L4, 4); memcpy(&af_w, &af_wc_P2.v.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P2/S23/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L5, 2); memcpy(&af_w, &af_wc_P2.v.f_L5, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P2/S23/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L6, 2); memcpy(&af_w, &af_wc_P2.v.f_L6, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=P2/S23/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L7, 2); memcpy(&af_w, &af_wc_P2.v.f_L7, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P2/S23/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_L8, 4); memcpy(&af_w, &af_wc_P2.v.f_S22.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P2/S23/S22/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S11.f_L9, 8); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S11.f_L9, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=P2/S23/S22/S11/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S11.f_L10, 2); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S11.f_L10, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=P2/S23/S22/S11/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_L12, 2); memcpy(&af_w, &af_wc_P2.v.f_S22.f_L12, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=P2/S23/S22/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_L13, 8); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P2/S23/S22/S19/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A15[0], 1); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_A15[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=P2/S23/S22/S19/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A15[1], 1); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_A15[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=P2/S23/S22/S19/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A15[2], 1); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_A15[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[2] path=P2/S23/S22/S19/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A15[3], 1); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_A15[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[3] path=P2/S23/S22/S19/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_L16, 8); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_L16, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P2/S23/S22/S19/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A18[0], 1); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_A18[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0] path=P2/S23/S22/S19/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A18[1], 1); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_A18[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[1] path=P2/S23/S22/S19/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A18[2], 1); memcpy(&af_w, &af_wc_P2.v.f_S22.f_S19.f_A18[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[2] path=P2/S23/S22/S19/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_A21[0], 8); memcpy(&af_w, &af_wc_P2.v.f_S22.f_A21[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0] path=P2/S23/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_A21[1], 8); memcpy(&af_w, &af_wc_P2.v.f_S22.f_A21[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[1] path=P2/S23/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 1); memcpy(&af_w, &af_wc_P3.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=P3/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L25, 4); memcpy(&af_w, &af_wc_P4.v.f_L25, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P4/S37/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L26, 8); memcpy(&af_w, &af_wc_P4.v.f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=P4/S37/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[0].f_A28[0], 1); memcpy(&af_w, &af_wc_P4.v.f_A32[0].f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0][0] path=P4/S37/A32[0]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[0].f_A30[0], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[0].f_A30[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][0] path=P4/S37/A32[0]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[0].f_A30[1], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[0].f_A30[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][1] path=P4/S37/A32[0]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[0].f_A30[2], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[0].f_A30[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][2] path=P4/S37/A32[0]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[1].f_A28[0], 1); memcpy(&af_w, &af_wc_P4.v.f_A32[1].f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[1][0] path=P4/S37/A32[1]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[1].f_A30[0], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[1].f_A30[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][0] path=P4/S37/A32[1]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[1].f_A30[1], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[1].f_A30[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][1] path=P4/S37/A32[1]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[1].f_A30[2], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[1].f_A30[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][2] path=P4/S37/A32[1]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[2].f_A28[0], 1); memcpy(&af_w, &af_wc_P4.v.f_A32[2].f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[2][0] path=P4/S37/A32[2]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[2].f_A30[0], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[2].f_A30[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[2][0] path=P4/S37/A32[2]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[2].f_A30[1], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[2].f_A30[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[2][1] path=P4/S37/A32[2]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[2].f_A30[2], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[2].f_A30[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[2][2] path=P4/S37/A32[2]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[3].f_A28[0], 1); memcpy(&af_w, &af_wc_P4.v.f_A32[3].f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[3][0] path=P4/S37/A32[3]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[3].f_A30[0], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[3].f_A30[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[3][0] path=P4/S37/A32[3]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[3].f_A30[1], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[3].f_A30[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[3][1] path=P4/S37/A32[3]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[3].f_A30[2], 8); memcpy(&af_w, &af_wc_P4.v.f_A32[3].f_A30[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[3][2] path=P4/S37/A32[3]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A34[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A34[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[0] path=P4/S37/A34[0]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A34[1], 4); memcpy(&af_w, &af_wc_P4.v.f_A34[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[1] path=P4/S37/A34[1]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A34[2], 4); memcpy(&af_w, &af_wc_P4.v.f_A34[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[2] path=P4/S37/A34[2]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A36[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A36[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[0] path=P4/S37/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A36[1], 4); memcpy(&af_w, &af_wc_P4.v.f_A36[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[1] path=P4/S37/A36[1]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A36[2], 4); memcpy(&af_w, &af_wc_P4.v.f_A36[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[2] path=P4/S37/A36[2]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L38, 1); memcpy(&af_w, &af_wc_P5.v.f_L38, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38 path=P5/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L40, 4); memcpy(&af_w, &af_wc_P6.v.f_L40, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40 path=P6/S43/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L41, 4); memcpy(&af_w, &af_wc_P6.v.f_L41, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=P6/S43/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L42, 1); memcpy(&af_w, &af_wc_P6.v.f_L42, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=P6/S43/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L0, 8); memcpy(&af_w, &af_wp_P0.v.f_L0, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S2/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L1, 1); memcpy(&af_w, &af_wp_P0.v.f_L1, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P0/S2/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P1/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L4, 4); memcpy(&af_w, &af_wp_P2.v.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P2/S23/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L5, 2); memcpy(&af_w, &af_wp_P2.v.f_L5, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P2/S23/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L6, 2); memcpy(&af_w, &af_wp_P2.v.f_L6, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=preserve:P2/S23/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L7, 2); memcpy(&af_w, &af_wp_P2.v.f_L7, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P2/S23/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_L8, 4); memcpy(&af_w, &af_wp_P2.v.f_S22.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P2/S23/S22/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S11.f_L9, 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S11.f_L9, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=preserve:P2/S23/S22/S11/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S11.f_L10, 2); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S11.f_L10, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10 path=preserve:P2/S23/S22/S11/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_L12, 2); memcpy(&af_w, &af_wp_P2.v.f_S22.f_L12, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=preserve:P2/S23/S22/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_L13, 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P2/S23/S22/S19/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_A15[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A15[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=preserve:P2/S23/S22/S19/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_A15[1], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A15[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=preserve:P2/S23/S22/S19/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_A15[2], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A15[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[2] path=preserve:P2/S23/S22/S19/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_A15[3], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A15[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[3] path=preserve:P2/S23/S22/S19/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_L16, 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_L16, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P2/S23/S22/S19/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_A18[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A18[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[0] path=preserve:P2/S23/S22/S19/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_A18[1], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A18[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[1] path=preserve:P2/S23/S22/S19/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_S19.f_A18[2], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A18[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17[2] path=preserve:P2/S23/S22/S19/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_A21[0], 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_A21[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[0] path=preserve:P2/S23/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S22.f_A21[1], 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_A21[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20[1] path=preserve:P2/S23/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v, 1); memcpy(&af_w, &af_wp_P3.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=preserve:P3/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L25, 4); memcpy(&af_w, &af_wp_P4.v.f_L25, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P4/S37/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L26, 8); memcpy(&af_w, &af_wp_P4.v.f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26 path=preserve:P4/S37/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[0].f_A28[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A32[0].f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0][0] path=preserve:P4/S37/A32[0]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[0].f_A30[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[0].f_A30[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][0] path=preserve:P4/S37/A32[0]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[0].f_A30[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[0].f_A30[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][1] path=preserve:P4/S37/A32[0]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[0].f_A30[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[0].f_A30[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][2] path=preserve:P4/S37/A32[0]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[1].f_A28[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A32[1].f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[1][0] path=preserve:P4/S37/A32[1]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[1].f_A30[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[1].f_A30[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][0] path=preserve:P4/S37/A32[1]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[1].f_A30[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[1].f_A30[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][1] path=preserve:P4/S37/A32[1]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[1].f_A30[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[1].f_A30[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][2] path=preserve:P4/S37/A32[1]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[2].f_A28[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A32[2].f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[2][0] path=preserve:P4/S37/A32[2]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[2].f_A30[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[2].f_A30[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[2][0] path=preserve:P4/S37/A32[2]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[2].f_A30[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[2].f_A30[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[2][1] path=preserve:P4/S37/A32[2]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[2].f_A30[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[2].f_A30[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[2][2] path=preserve:P4/S37/A32[2]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[3].f_A28[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A32[3].f_A28[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[3][0] path=preserve:P4/S37/A32[3]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[3].f_A30[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[3].f_A30[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[3][0] path=preserve:P4/S37/A32[3]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[3].f_A30[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[3].f_A30[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[3][1] path=preserve:P4/S37/A32[3]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A32[3].f_A30[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[3].f_A30[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[3][2] path=preserve:P4/S37/A32[3]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A34[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A34[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[0] path=preserve:P4/S37/A34[0]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A34[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A34[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[1] path=preserve:P4/S37/A34[1]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A34[2], 4); memcpy(&af_w, &af_wp_P4.v.f_A34[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33[2] path=preserve:P4/S37/A34[2]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A36[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A36[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[0] path=preserve:P4/S37/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A36[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A36[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[1] path=preserve:P4/S37/A36[1]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A36[2], 4); memcpy(&af_w, &af_wp_P4.v.f_A36[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[2] path=preserve:P4/S37/A36[2]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L38, 1); memcpy(&af_w, &af_wp_P5.v.f_L38, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38 path=preserve:P5/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L40, 4); memcpy(&af_w, &af_wp_P6.v.f_L40, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40 path=preserve:P6/S43/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L41, 4); memcpy(&af_w, &af_wp_P6.v.f_L41, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41 path=preserve:P6/S43/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L42, 1); memcpy(&af_w, &af_wp_P6.v.f_L42, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=preserve:P6/S43/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A45[0], 1); memcpy(&af_w, &af_exp.f_A45[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L44[0] path=RET/S52/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A45[1], 1); memcpy(&af_w, &af_exp.f_A45[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L44[1] path=RET/S52/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A45[2], 1); memcpy(&af_w, &af_exp.f_A45[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L44[2] path=RET/S52/A45[2]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L46, 4); memcpy(&af_w, &af_exp.f_L46, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L46 path=RET/S52/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L47, 4); memcpy(&af_w, &af_exp.f_L47, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L47 path=RET/S52/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S50.f_L48, 4); memcpy(&af_w, &af_exp.f_S50.f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L48 path=RET/S52/S50/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S50.f_L49, 1); memcpy(&af_w, &af_exp.f_S50.f_L49, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L49 path=RET/S52/S50/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L51, 2); memcpy(&af_w, &af_exp.f_L51, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L51 path=RET/S52/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v, af_wl_P5.v, af_wl_P6.v);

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
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 8); memcpy(&af_w, &af_wl_P0.v.f_L0, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S2/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L1, 1); memcpy(&af_w, &af_wl_P0.v.f_L1, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P0/S2/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wl_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P1/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L4, 4); memcpy(&af_w, &af_wl_P2.v.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P2/S23/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L5, 2); memcpy(&af_w, &af_wl_P2.v.f_L5, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P2/S23/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L6, 2); memcpy(&af_w, &af_wl_P2.v.f_L6, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=P2/S23/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L7, 2); memcpy(&af_w, &af_wl_P2.v.f_L7, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P2/S23/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_L8, 4); memcpy(&af_w, &af_wl_P2.v.f_S22.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P2/S23/S22/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S11.f_L9, 8); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S11.f_L9, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=P2/S23/S22/S11/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S11.f_L10, 2); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S11.f_L10, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=P2/S23/S22/S11/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_L12, 2); memcpy(&af_w, &af_wl_P2.v.f_S22.f_L12, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=P2/S23/S22/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_L13, 8); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P2/S23/S22/S19/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A15[0], 1); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_A15[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=P2/S23/S22/S19/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A15[1], 1); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_A15[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=P2/S23/S22/S19/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A15[2], 1); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_A15[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[2] path=P2/S23/S22/S19/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A15[3], 1); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_A15[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[3] path=P2/S23/S22/S19/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_L16, 8); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_L16, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P2/S23/S22/S19/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A18[0], 1); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_A18[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0] path=P2/S23/S22/S19/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A18[1], 1); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_A18[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[1] path=P2/S23/S22/S19/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_S19.f_A18[2], 1); memcpy(&af_w, &af_wl_P2.v.f_S22.f_S19.f_A18[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[2] path=P2/S23/S22/S19/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_A21[0], 8); memcpy(&af_w, &af_wl_P2.v.f_S22.f_A21[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0] path=P2/S23/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S22.f_A21[1], 8); memcpy(&af_w, &af_wl_P2.v.f_S22.f_A21[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[1] path=P2/S23/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 1); memcpy(&af_w, &af_wl_P3.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=P3/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L25, 4); memcpy(&af_w, &af_wl_P4.v.f_L25, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P4/S37/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L26, 8); memcpy(&af_w, &af_wl_P4.v.f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=P4/S37/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[0].f_A28[0], 1); memcpy(&af_w, &af_wl_P4.v.f_A32[0].f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0][0] path=P4/S37/A32[0]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[0].f_A30[0], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[0].f_A30[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][0] path=P4/S37/A32[0]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[0].f_A30[1], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[0].f_A30[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][1] path=P4/S37/A32[0]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[0].f_A30[2], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[0].f_A30[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][2] path=P4/S37/A32[0]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[1].f_A28[0], 1); memcpy(&af_w, &af_wl_P4.v.f_A32[1].f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[1][0] path=P4/S37/A32[1]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[1].f_A30[0], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[1].f_A30[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][0] path=P4/S37/A32[1]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[1].f_A30[1], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[1].f_A30[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][1] path=P4/S37/A32[1]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[1].f_A30[2], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[1].f_A30[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][2] path=P4/S37/A32[1]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[2].f_A28[0], 1); memcpy(&af_w, &af_wl_P4.v.f_A32[2].f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[2][0] path=P4/S37/A32[2]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[2].f_A30[0], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[2].f_A30[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[2][0] path=P4/S37/A32[2]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[2].f_A30[1], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[2].f_A30[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[2][1] path=P4/S37/A32[2]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[2].f_A30[2], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[2].f_A30[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[2][2] path=P4/S37/A32[2]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[3].f_A28[0], 1); memcpy(&af_w, &af_wl_P4.v.f_A32[3].f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[3][0] path=P4/S37/A32[3]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[3].f_A30[0], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[3].f_A30[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[3][0] path=P4/S37/A32[3]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[3].f_A30[1], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[3].f_A30[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[3][1] path=P4/S37/A32[3]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A32[3].f_A30[2], 8); memcpy(&af_w, &af_wl_P4.v.f_A32[3].f_A30[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[3][2] path=P4/S37/A32[3]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A34[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A34[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[0] path=P4/S37/A34[0]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A34[1], 4); memcpy(&af_w, &af_wl_P4.v.f_A34[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[1] path=P4/S37/A34[1]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A34[2], 4); memcpy(&af_w, &af_wl_P4.v.f_A34[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[2] path=P4/S37/A34[2]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A36[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A36[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[0] path=P4/S37/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A36[1], 4); memcpy(&af_w, &af_wl_P4.v.f_A36[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[1] path=P4/S37/A36[1]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A36[2], 4); memcpy(&af_w, &af_wl_P4.v.f_A36[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[2] path=P4/S37/A36[2]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L38, 1); memcpy(&af_w, &af_wl_P5.v.f_L38, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38 path=P5/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L40, 4); memcpy(&af_w, &af_wl_P6.v.f_L40, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40 path=P6/S43/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L41, 4); memcpy(&af_w, &af_wl_P6.v.f_L41, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=P6/S43/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L42, 1); memcpy(&af_w, &af_wl_P6.v.f_L42, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=P6/S43/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L0, 8); memcpy(&af_w, &af_wp_P0.v.f_L0, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S2/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L1, 1); memcpy(&af_w, &af_wp_P0.v.f_L1, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P0/S2/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P1/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L4, 4); memcpy(&af_w, &af_wp_P2.v.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P2/S23/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L5, 2); memcpy(&af_w, &af_wp_P2.v.f_L5, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P2/S23/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L6, 2); memcpy(&af_w, &af_wp_P2.v.f_L6, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=preserve-closure:P2/S23/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L7, 2); memcpy(&af_w, &af_wp_P2.v.f_L7, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P2/S23/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_L8, 4); memcpy(&af_w, &af_wp_P2.v.f_S22.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P2/S23/S22/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S11.f_L9, 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S11.f_L9, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=preserve-closure:P2/S23/S22/S11/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S11.f_L10, 2); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S11.f_L10, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10 path=preserve-closure:P2/S23/S22/S11/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_L12, 2); memcpy(&af_w, &af_wp_P2.v.f_S22.f_L12, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=preserve-closure:P2/S23/S22/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_L13, 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P2/S23/S22/S19/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_A15[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A15[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=preserve-closure:P2/S23/S22/S19/A15[0]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_A15[1], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A15[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=preserve-closure:P2/S23/S22/S19/A15[1]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_A15[2], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A15[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[2] path=preserve-closure:P2/S23/S22/S19/A15[2]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_A15[3], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A15[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[3] path=preserve-closure:P2/S23/S22/S19/A15[3]/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_L16, 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_L16, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P2/S23/S22/S19/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_A18[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A18[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[0] path=preserve-closure:P2/S23/S22/S19/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_A18[1], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A18[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[1] path=preserve-closure:P2/S23/S22/S19/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_S19.f_A18[2], 1); memcpy(&af_w, &af_wp_P2.v.f_S22.f_S19.f_A18[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17[2] path=preserve-closure:P2/S23/S22/S19/A18[2]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_A21[0], 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_A21[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[0] path=preserve-closure:P2/S23/S22/A21[0]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S22.f_A21[1], 8); memcpy(&af_w, &af_wp_P2.v.f_S22.f_A21[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20[1] path=preserve-closure:P2/S23/S22/A21[1]/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v, 1); memcpy(&af_w, &af_wp_P3.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=preserve-closure:P3/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L25, 4); memcpy(&af_w, &af_wp_P4.v.f_L25, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P4/S37/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L26, 8); memcpy(&af_w, &af_wp_P4.v.f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26 path=preserve-closure:P4/S37/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[0].f_A28[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A32[0].f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0][0] path=preserve-closure:P4/S37/A32[0]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[0].f_A30[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[0].f_A30[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][0] path=preserve-closure:P4/S37/A32[0]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[0].f_A30[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[0].f_A30[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][1] path=preserve-closure:P4/S37/A32[0]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[0].f_A30[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[0].f_A30[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][2] path=preserve-closure:P4/S37/A32[0]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[1].f_A28[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A32[1].f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[1][0] path=preserve-closure:P4/S37/A32[1]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[1].f_A30[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[1].f_A30[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][0] path=preserve-closure:P4/S37/A32[1]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[1].f_A30[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[1].f_A30[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][1] path=preserve-closure:P4/S37/A32[1]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[1].f_A30[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[1].f_A30[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][2] path=preserve-closure:P4/S37/A32[1]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[2].f_A28[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A32[2].f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[2][0] path=preserve-closure:P4/S37/A32[2]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[2].f_A30[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[2].f_A30[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[2][0] path=preserve-closure:P4/S37/A32[2]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[2].f_A30[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[2].f_A30[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[2][1] path=preserve-closure:P4/S37/A32[2]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[2].f_A30[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[2].f_A30[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[2][2] path=preserve-closure:P4/S37/A32[2]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[3].f_A28[0], 1); memcpy(&af_w, &af_wp_P4.v.f_A32[3].f_A28[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[3][0] path=preserve-closure:P4/S37/A32[3]/S31/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[3].f_A30[0], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[3].f_A30[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[3][0] path=preserve-closure:P4/S37/A32[3]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[3].f_A30[1], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[3].f_A30[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[3][1] path=preserve-closure:P4/S37/A32[3]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A32[3].f_A30[2], 8); memcpy(&af_w, &af_wp_P4.v.f_A32[3].f_A30[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[3][2] path=preserve-closure:P4/S37/A32[3]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A34[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A34[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[0] path=preserve-closure:P4/S37/A34[0]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A34[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A34[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[1] path=preserve-closure:P4/S37/A34[1]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A34[2], 4); memcpy(&af_w, &af_wp_P4.v.f_A34[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33[2] path=preserve-closure:P4/S37/A34[2]/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A36[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A36[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[0] path=preserve-closure:P4/S37/A36[0]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A36[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A36[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[1] path=preserve-closure:P4/S37/A36[1]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A36[2], 4); memcpy(&af_w, &af_wp_P4.v.f_A36[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[2] path=preserve-closure:P4/S37/A36[2]/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L38, 1); memcpy(&af_w, &af_wp_P5.v.f_L38, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38 path=preserve-closure:P5/S39/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L40, 4); memcpy(&af_w, &af_wp_P6.v.f_L40, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40 path=preserve-closure:P6/S43/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L41, 4); memcpy(&af_w, &af_wp_P6.v.f_L41, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41 path=preserve-closure:P6/S43/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L42, 1); memcpy(&af_w, &af_wp_P6.v.f_L42, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=preserve-closure:P6/S43/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A45[0], 1); memcpy(&af_w, &af_exp.f_A45[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L44[0] path=RET/S52/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A45[1], 1); memcpy(&af_w, &af_exp.f_A45[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L44[1] path=RET/S52/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A45[2], 1); memcpy(&af_w, &af_exp.f_A45[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L44[2] path=RET/S52/A45[2]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L46, 4); memcpy(&af_w, &af_exp.f_L46, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L46 path=RET/S52/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L47, 4); memcpy(&af_w, &af_exp.f_L47, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L47 path=RET/S52/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_S50.f_L48, 4); memcpy(&af_w, &af_exp.f_S50.f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L48 path=RET/S52/S50/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_S50.f_L49, 1); memcpy(&af_w, &af_exp.f_S50.f_L49, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L49 path=RET/S52/S50/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L51, 2); memcpy(&af_w, &af_exp.f_L51, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L51 path=RET/S52/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A45[0], 1); memcpy(&af_w, &af_rc_cl.v.f_A45[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L44[0] path=cross:RET/S52/A45[0]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A45[1], 1); memcpy(&af_w, &af_rc_cl.v.f_A45[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L44[1] path=cross:RET/S52/A45[1]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A45[2], 1); memcpy(&af_w, &af_rc_cl.v.f_A45[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L44[2] path=cross:RET/S52/A45[2]/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L46, 4); memcpy(&af_w, &af_rc_cl.v.f_L46, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L46 path=cross:RET/S52/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L47, 4); memcpy(&af_w, &af_rc_cl.v.f_L47, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L47 path=cross:RET/S52/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S50.f_L48, 4); memcpy(&af_w, &af_rc_cl.v.f_S50.f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L48 path=cross:RET/S52/S50/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S50.f_L49, 1); memcpy(&af_w, &af_rc_cl.v.f_S50.f_L49, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L49 path=cross:RET/S52/S50/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L51, 2); memcpy(&af_w, &af_rc_cl.v.f_L51, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L51 path=cross:RET/S52/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
