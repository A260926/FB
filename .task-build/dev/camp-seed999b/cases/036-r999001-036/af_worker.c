/* AUTO-GENERATED two-direction oracle worker for case r999001-036. */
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

static ffi_type *af_ffi_S5_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S5 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S5_el };

static ffi_type *af_ffi_S12_el[] = {
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S12 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S12_el };

static ffi_type *af_ffi_S20_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S20 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S20_el };

static ffi_type *af_ffi_S22_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_float,
    &af_ffi_S20,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S22 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S22_el };

static ffi_type *af_ffi_S23_el[] = {
    &ffi_type_uint16,
    &af_ffi_S12,
    &ffi_type_uint16,
    &af_ffi_S22,
    NULL
};
static ffi_type af_ffi_S23 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S23_el };

static ffi_type *af_ffi_S26_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S26 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S26_el };

static ffi_type *af_ffi_S30_el[] = {
    &af_ffi_S26,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S30 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S30_el };

static ffi_type *af_ffi_S36_el[] = {
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S36 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S36_el };

static ffi_type *af_ffi_S49_el[] = {
    &ffi_type_uint64,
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
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S49 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S49_el };

static void af_emit_ffi_layout(void) {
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    af_R_t af_r;
    af_r.f_A40[0] = (uint64_t)((p_P4.f_S12.f_L8) + (2));
    af_r.f_A40[1] = (uint64_t)((p_P5.f_A29[0]) + (1));
    af_r.f_A40[2] = (uint64_t)((p_P9) + (p_P5.f_A29[1]));
    af_r.f_A40[3] = (uint64_t)(p_P5.f_A27[0].f_A25[3]);
    af_r.f_A42[0] = (double)((p_P7) + (p_P4.f_S12.f_L8));
    af_r.f_A42[1] = (double)((p_P4.f_S22.f_L16) + (p_P5.f_A27[0].f_A25[3]));
    af_r.f_A42[2] = (double)((p_P7) + (p_P5.f_A27[0].f_A25[2]));
    af_r.f_L43 = (uint64_t)((p_P10) + (p_P5.f_A27[0].f_A25[3]));
    af_r.f_L44 = (double)((p_P10) + (p_P5.f_A29[0]));
    af_r.f_A46[0] = (float)((p_P7) + (3));
    af_r.f_A46[1] = (float)(p_P2.f_L4);
    af_r.f_A48[0] = (int32_t)((p_P4.f_S22.f_L17) + (2));
    af_r.f_A48[1] = (int32_t)((p_P4.f_S12.f_L11) + (2));
    af_r.f_A48[2] = (int32_t)((p_P0) + (p_P5.f_A27[0].f_A25[2]));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L2, &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_L3, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_L4, &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x00000000c0400000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_L7, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S12.f_L8, &af_b, 4); }
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_S12.f_A10[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_S12.f_A10[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S12.f_L11, &af_b, 1); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_A14[0], &af_b, 2); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_S22.f_L15, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S22.f_L16, &af_b, 2); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_S22.f_L17, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S22.f_S20.f_A19[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_S22.f_L21, &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x0000000044800000ULL; memcpy(&(*dst).f_A27[0].f_A25[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A27[0].f_A25[1], &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_A27[0].f_A25[2], &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_A27[0].f_A25[3], &af_b, 4); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_A29[0], &af_b, 8); }
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_A29[1], &af_b, 8); }
    { uint64_t af_b = 0xc000000000000000ULL; memcpy(&(*dst).f_A29[2], &af_b, 8); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x4050000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_L33, &af_b, 4); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_L34, &af_b, 2); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_L35, &af_b, 4); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 4); }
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
    printf("AFCASE r999001-036\n");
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
    af_argtypes[2] = &af_ffi_S5;
    af_argtypes[3] = &ffi_type_float;
    af_argtypes[4] = &af_ffi_S23;
    af_argtypes[5] = &af_ffi_S30;
    af_argtypes[6] = &ffi_type_double;
    af_argtypes[7] = &ffi_type_float;
    af_argtypes[8] = &af_ffi_S36;
    af_argtypes[9] = &ffi_type_sint8;
    af_argtypes[10] = &ffi_type_sint32;
    af_argtypes[11] = NULL;
    ffi_type *af_rtype = &af_ffi_S49;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A40[0], 8); memcpy(&af_w, &af_exp.f_A40[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L39[0] path=RET/S49/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A40[1], 8); memcpy(&af_w, &af_exp.f_A40[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L39[1] path=RET/S49/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A40[2], 8); memcpy(&af_w, &af_exp.f_A40[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L39[2] path=RET/S49/A40[2]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A40[3], 8); memcpy(&af_w, &af_exp.f_A40[3], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L39[3] path=RET/S49/A40[3]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A42[0], 8); memcpy(&af_w, &af_exp.f_A42[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L41[0] path=RET/S49/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A42[1], 8); memcpy(&af_w, &af_exp.f_A42[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L41[1] path=RET/S49/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A42[2], 8); memcpy(&af_w, &af_exp.f_A42[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L41[2] path=RET/S49/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L43, 8); memcpy(&af_w, &af_exp.f_L43, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L43 path=RET/S49/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L44, 8); memcpy(&af_w, &af_exp.f_L44, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L44 path=RET/S49/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A46[0], 4); memcpy(&af_w, &af_exp.f_A46[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L45[0] path=RET/S49/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A46[1], 4); memcpy(&af_w, &af_exp.f_A46[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L45[1] path=RET/S49/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A48[0], 4); memcpy(&af_w, &af_exp.f_A48[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L47[0] path=RET/S49/A48[0]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A48[1], 4); memcpy(&af_w, &af_exp.f_A48[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L47[1] path=RET/S49/A48[1]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A48[2], 4); memcpy(&af_w, &af_exp.f_A48[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L47[2] path=RET/S49/A48[2]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P2/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L3, 8); memcpy(&af_w, &af_wc_P2.v.f_L3, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P2/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L4, 4); memcpy(&af_w, &af_wc_P2.v.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P2/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 4); memcpy(&af_w, &af_wc_P3.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=P3/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L7, 2); memcpy(&af_w, &af_wc_P4.v.f_L7, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P4/S23/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S12.f_L8, 4); memcpy(&af_w, &af_wc_P4.v.f_S12.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P4/S23/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S12.f_A10[0], 4); memcpy(&af_w, &af_wc_P4.v.f_S12.f_A10[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=P4/S23/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S12.f_A10[1], 4); memcpy(&af_w, &af_wc_P4.v.f_S12.f_A10[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=P4/S23/S12/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S12.f_L11, 1); memcpy(&af_w, &af_wc_P4.v.f_S12.f_L11, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P4/S23/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A14[0], 2); memcpy(&af_w, &af_wc_P4.v.f_A14[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=P4/S23/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_L15, 8); memcpy(&af_w, &af_wc_P4.v.f_S22.f_L15, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=P4/S23/S22/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_L16, 2); memcpy(&af_w, &af_wc_P4.v.f_S22.f_L16, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P4/S23/S22/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_L17, 4); memcpy(&af_w, &af_wc_P4.v.f_S22.f_L17, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P4/S23/S22/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_S20.f_A19[0], 4); memcpy(&af_w, &af_wc_P4.v.f_S22.f_S20.f_A19[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=P4/S23/S22/S20/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_L21, 4); memcpy(&af_w, &af_wc_P4.v.f_S22.f_L21, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P4/S23/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A27[0].f_A25[0], 4); memcpy(&af_w, &af_wc_P5.v.f_A27[0].f_A25[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0][0] path=P5/S30/A27[0]/S26/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A27[0].f_A25[1], 4); memcpy(&af_w, &af_wc_P5.v.f_A27[0].f_A25[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0][1] path=P5/S30/A27[0]/S26/A25[1]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A27[0].f_A25[2], 4); memcpy(&af_w, &af_wc_P5.v.f_A27[0].f_A25[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0][2] path=P5/S30/A27[0]/S26/A25[2]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A27[0].f_A25[3], 4); memcpy(&af_w, &af_wc_P5.v.f_A27[0].f_A25[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0][3] path=P5/S30/A27[0]/S26/A25[3]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A29[0], 8); memcpy(&af_w, &af_wc_P5.v.f_A29[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=P5/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A29[1], 8); memcpy(&af_w, &af_wc_P5.v.f_A29[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=P5/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A29[2], 8); memcpy(&af_w, &af_wc_P5.v.f_A29[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=P5/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 8); memcpy(&af_w, &af_wc_P6.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=P6/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 4); memcpy(&af_w, &af_wc_P7.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P7/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L33, 4); memcpy(&af_w, &af_wc_P8.v.f_L33, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P8/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L34, 2); memcpy(&af_w, &af_wc_P8.v.f_L34, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=P8/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L35, 4); memcpy(&af_w, &af_wc_P8.v.f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P8/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 1); memcpy(&af_w, &af_wc_P9.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=P9/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10, 4); memcpy(&af_w, &af_wc_P10.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38 path=P10/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 2); memcpy(&af_w, &af_wp_P1.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L2, 8); memcpy(&af_w, &af_wp_P2.v.f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P2/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L3, 8); memcpy(&af_w, &af_wp_P2.v.f_L3, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P2/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L4, 4); memcpy(&af_w, &af_wp_P2.v.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P2/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v, 4); memcpy(&af_w, &af_wp_P3.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=preserve:P3/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L7, 2); memcpy(&af_w, &af_wp_P4.v.f_L7, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P4/S23/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S12.f_L8, 4); memcpy(&af_w, &af_wp_P4.v.f_S12.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P4/S23/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S12.f_A10[0], 4); memcpy(&af_w, &af_wp_P4.v.f_S12.f_A10[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=preserve:P4/S23/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S12.f_A10[1], 4); memcpy(&af_w, &af_wp_P4.v.f_S12.f_A10[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=preserve:P4/S23/S12/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S12.f_L11, 1); memcpy(&af_w, &af_wp_P4.v.f_S12.f_L11, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P4/S23/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A14[0], 2); memcpy(&af_w, &af_wp_P4.v.f_A14[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=preserve:P4/S23/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S22.f_L15, 8); memcpy(&af_w, &af_wp_P4.v.f_S22.f_L15, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=preserve:P4/S23/S22/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S22.f_L16, 2); memcpy(&af_w, &af_wp_P4.v.f_S22.f_L16, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P4/S23/S22/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S22.f_L17, 4); memcpy(&af_w, &af_wp_P4.v.f_S22.f_L17, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P4/S23/S22/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S22.f_S20.f_A19[0], 4); memcpy(&af_w, &af_wp_P4.v.f_S22.f_S20.f_A19[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=preserve:P4/S23/S22/S20/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_S22.f_L21, 4); memcpy(&af_w, &af_wp_P4.v.f_S22.f_L21, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P4/S23/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A27[0].f_A25[0], 4); memcpy(&af_w, &af_wp_P5.v.f_A27[0].f_A25[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0][0] path=preserve:P5/S30/A27[0]/S26/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A27[0].f_A25[1], 4); memcpy(&af_w, &af_wp_P5.v.f_A27[0].f_A25[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0][1] path=preserve:P5/S30/A27[0]/S26/A25[1]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A27[0].f_A25[2], 4); memcpy(&af_w, &af_wp_P5.v.f_A27[0].f_A25[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0][2] path=preserve:P5/S30/A27[0]/S26/A25[2]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A27[0].f_A25[3], 4); memcpy(&af_w, &af_wp_P5.v.f_A27[0].f_A25[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0][3] path=preserve:P5/S30/A27[0]/S26/A25[3]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A29[0], 8); memcpy(&af_w, &af_wp_P5.v.f_A29[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=preserve:P5/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A29[1], 8); memcpy(&af_w, &af_wp_P5.v.f_A29[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=preserve:P5/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A29[2], 8); memcpy(&af_w, &af_wp_P5.v.f_A29[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=preserve:P5/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v, 8); memcpy(&af_w, &af_wp_P6.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=preserve:P6/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 4); memcpy(&af_w, &af_wp_P7.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P7/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L33, 4); memcpy(&af_w, &af_wp_P8.v.f_L33, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P8/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L34, 2); memcpy(&af_w, &af_wp_P8.v.f_L34, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=preserve:P8/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L35, 4); memcpy(&af_w, &af_wp_P8.v.f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P8/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v, 1); memcpy(&af_w, &af_wp_P9.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=preserve:P9/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v, 4); memcpy(&af_w, &af_wp_P10.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38 path=preserve:P10/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[0], 8); memcpy(&af_w, &af_exp.f_A40[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L39[0] path=RET/S49/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[1], 8); memcpy(&af_w, &af_exp.f_A40[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L39[1] path=RET/S49/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[2], 8); memcpy(&af_w, &af_exp.f_A40[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L39[2] path=RET/S49/A40[2]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[3], 8); memcpy(&af_w, &af_exp.f_A40[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L39[3] path=RET/S49/A40[3]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A42[0], 8); memcpy(&af_w, &af_exp.f_A42[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L41[0] path=RET/S49/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A42[1], 8); memcpy(&af_w, &af_exp.f_A42[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L41[1] path=RET/S49/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A42[2], 8); memcpy(&af_w, &af_exp.f_A42[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L41[2] path=RET/S49/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L43, 8); memcpy(&af_w, &af_exp.f_L43, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L43 path=RET/S49/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L44, 8); memcpy(&af_w, &af_exp.f_L44, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L44 path=RET/S49/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A46[0], 4); memcpy(&af_w, &af_exp.f_A46[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L45[0] path=RET/S49/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A46[1], 4); memcpy(&af_w, &af_exp.f_A46[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L45[1] path=RET/S49/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A48[0], 4); memcpy(&af_w, &af_exp.f_A48[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L47[0] path=RET/S49/A48[0]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A48[1], 4); memcpy(&af_w, &af_exp.f_A48[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L47[1] path=RET/S49/A48[1]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A48[2], 4); memcpy(&af_w, &af_exp.f_A48[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L47[2] path=RET/S49/A48[2]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P2/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L3, 8); memcpy(&af_w, &af_wl_P2.v.f_L3, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P2/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L4, 4); memcpy(&af_w, &af_wl_P2.v.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P2/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 4); memcpy(&af_w, &af_wl_P3.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=P3/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L7, 2); memcpy(&af_w, &af_wl_P4.v.f_L7, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P4/S23/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S12.f_L8, 4); memcpy(&af_w, &af_wl_P4.v.f_S12.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P4/S23/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S12.f_A10[0], 4); memcpy(&af_w, &af_wl_P4.v.f_S12.f_A10[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=P4/S23/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S12.f_A10[1], 4); memcpy(&af_w, &af_wl_P4.v.f_S12.f_A10[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=P4/S23/S12/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S12.f_L11, 1); memcpy(&af_w, &af_wl_P4.v.f_S12.f_L11, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P4/S23/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A14[0], 2); memcpy(&af_w, &af_wl_P4.v.f_A14[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=P4/S23/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_L15, 8); memcpy(&af_w, &af_wl_P4.v.f_S22.f_L15, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=P4/S23/S22/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_L16, 2); memcpy(&af_w, &af_wl_P4.v.f_S22.f_L16, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P4/S23/S22/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_L17, 4); memcpy(&af_w, &af_wl_P4.v.f_S22.f_L17, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P4/S23/S22/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_S20.f_A19[0], 4); memcpy(&af_w, &af_wl_P4.v.f_S22.f_S20.f_A19[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=P4/S23/S22/S20/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_S22.f_L21, 4); memcpy(&af_w, &af_wl_P4.v.f_S22.f_L21, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P4/S23/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A27[0].f_A25[0], 4); memcpy(&af_w, &af_wl_P5.v.f_A27[0].f_A25[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0][0] path=P5/S30/A27[0]/S26/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A27[0].f_A25[1], 4); memcpy(&af_w, &af_wl_P5.v.f_A27[0].f_A25[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0][1] path=P5/S30/A27[0]/S26/A25[1]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A27[0].f_A25[2], 4); memcpy(&af_w, &af_wl_P5.v.f_A27[0].f_A25[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0][2] path=P5/S30/A27[0]/S26/A25[2]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A27[0].f_A25[3], 4); memcpy(&af_w, &af_wl_P5.v.f_A27[0].f_A25[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0][3] path=P5/S30/A27[0]/S26/A25[3]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A29[0], 8); memcpy(&af_w, &af_wl_P5.v.f_A29[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=P5/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A29[1], 8); memcpy(&af_w, &af_wl_P5.v.f_A29[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=P5/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A29[2], 8); memcpy(&af_w, &af_wl_P5.v.f_A29[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=P5/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 8); memcpy(&af_w, &af_wl_P6.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=P6/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 4); memcpy(&af_w, &af_wl_P7.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P7/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L33, 4); memcpy(&af_w, &af_wl_P8.v.f_L33, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P8/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L34, 2); memcpy(&af_w, &af_wl_P8.v.f_L34, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=P8/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L35, 4); memcpy(&af_w, &af_wl_P8.v.f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P8/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9, 1); memcpy(&af_w, &af_wl_P9.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=P9/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10, 4); memcpy(&af_w, &af_wl_P10.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38 path=P10/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 2); memcpy(&af_w, &af_wp_P1.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L2, 8); memcpy(&af_w, &af_wp_P2.v.f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P2/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L3, 8); memcpy(&af_w, &af_wp_P2.v.f_L3, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P2/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L4, 4); memcpy(&af_w, &af_wp_P2.v.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P2/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v, 4); memcpy(&af_w, &af_wp_P3.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=preserve-closure:P3/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L7, 2); memcpy(&af_w, &af_wp_P4.v.f_L7, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P4/S23/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S12.f_L8, 4); memcpy(&af_w, &af_wp_P4.v.f_S12.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P4/S23/S12/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S12.f_A10[0], 4); memcpy(&af_w, &af_wp_P4.v.f_S12.f_A10[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=preserve-closure:P4/S23/S12/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S12.f_A10[1], 4); memcpy(&af_w, &af_wp_P4.v.f_S12.f_A10[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=preserve-closure:P4/S23/S12/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S12.f_L11, 1); memcpy(&af_w, &af_wp_P4.v.f_S12.f_L11, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P4/S23/S12/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A14[0], 2); memcpy(&af_w, &af_wp_P4.v.f_A14[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=preserve-closure:P4/S23/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S22.f_L15, 8); memcpy(&af_w, &af_wp_P4.v.f_S22.f_L15, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=preserve-closure:P4/S23/S22/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S22.f_L16, 2); memcpy(&af_w, &af_wp_P4.v.f_S22.f_L16, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P4/S23/S22/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S22.f_L17, 4); memcpy(&af_w, &af_wp_P4.v.f_S22.f_L17, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P4/S23/S22/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S22.f_S20.f_A19[0], 4); memcpy(&af_w, &af_wp_P4.v.f_S22.f_S20.f_A19[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=preserve-closure:P4/S23/S22/S20/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_S22.f_L21, 4); memcpy(&af_w, &af_wp_P4.v.f_S22.f_L21, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P4/S23/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A27[0].f_A25[0], 4); memcpy(&af_w, &af_wp_P5.v.f_A27[0].f_A25[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0][0] path=preserve-closure:P5/S30/A27[0]/S26/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A27[0].f_A25[1], 4); memcpy(&af_w, &af_wp_P5.v.f_A27[0].f_A25[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0][1] path=preserve-closure:P5/S30/A27[0]/S26/A25[1]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A27[0].f_A25[2], 4); memcpy(&af_w, &af_wp_P5.v.f_A27[0].f_A25[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0][2] path=preserve-closure:P5/S30/A27[0]/S26/A25[2]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A27[0].f_A25[3], 4); memcpy(&af_w, &af_wp_P5.v.f_A27[0].f_A25[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0][3] path=preserve-closure:P5/S30/A27[0]/S26/A25[3]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A29[0], 8); memcpy(&af_w, &af_wp_P5.v.f_A29[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=preserve-closure:P5/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A29[1], 8); memcpy(&af_w, &af_wp_P5.v.f_A29[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=preserve-closure:P5/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A29[2], 8); memcpy(&af_w, &af_wp_P5.v.f_A29[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=preserve-closure:P5/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v, 8); memcpy(&af_w, &af_wp_P6.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=preserve-closure:P6/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 4); memcpy(&af_w, &af_wp_P7.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P7/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L33, 4); memcpy(&af_w, &af_wp_P8.v.f_L33, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P8/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L34, 2); memcpy(&af_w, &af_wp_P8.v.f_L34, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=preserve-closure:P8/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L35, 4); memcpy(&af_w, &af_wp_P8.v.f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P8/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v, 1); memcpy(&af_w, &af_wp_P9.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=preserve-closure:P9/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v, 4); memcpy(&af_w, &af_wp_P10.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38 path=preserve-closure:P10/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A40[0], 8); memcpy(&af_w, &af_exp.f_A40[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L39[0] path=RET/S49/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A40[1], 8); memcpy(&af_w, &af_exp.f_A40[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L39[1] path=RET/S49/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A40[2], 8); memcpy(&af_w, &af_exp.f_A40[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L39[2] path=RET/S49/A40[2]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A40[3], 8); memcpy(&af_w, &af_exp.f_A40[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L39[3] path=RET/S49/A40[3]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A42[0], 8); memcpy(&af_w, &af_exp.f_A42[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L41[0] path=RET/S49/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A42[1], 8); memcpy(&af_w, &af_exp.f_A42[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L41[1] path=RET/S49/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A42[2], 8); memcpy(&af_w, &af_exp.f_A42[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L41[2] path=RET/S49/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L43, 8); memcpy(&af_w, &af_exp.f_L43, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L43 path=RET/S49/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L44, 8); memcpy(&af_w, &af_exp.f_L44, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L44 path=RET/S49/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A46[0], 4); memcpy(&af_w, &af_exp.f_A46[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L45[0] path=RET/S49/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A46[1], 4); memcpy(&af_w, &af_exp.f_A46[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L45[1] path=RET/S49/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A48[0], 4); memcpy(&af_w, &af_exp.f_A48[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L47[0] path=RET/S49/A48[0]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A48[1], 4); memcpy(&af_w, &af_exp.f_A48[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L47[1] path=RET/S49/A48[1]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A48[2], 4); memcpy(&af_w, &af_exp.f_A48[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L47[2] path=RET/S49/A48[2]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A40[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L39[0] path=cross:RET/S49/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A40[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L39[1] path=cross:RET/S49/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A40[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L39[2] path=cross:RET/S49/A40[2]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[3], 8); memcpy(&af_w, &af_rc_cl.v.f_A40[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L39[3] path=cross:RET/S49/A40[3]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A42[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A42[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L41[0] path=cross:RET/S49/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A42[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A42[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L41[1] path=cross:RET/S49/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A42[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A42[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L41[2] path=cross:RET/S49/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L43, 8); memcpy(&af_w, &af_rc_cl.v.f_L43, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L43 path=cross:RET/S49/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L44, 8); memcpy(&af_w, &af_rc_cl.v.f_L44, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L44 path=cross:RET/S49/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A46[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A46[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L45[0] path=cross:RET/S49/A46[0]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A46[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A46[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L45[1] path=cross:RET/S49/A46[1]/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A48[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A48[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L47[0] path=cross:RET/S49/A48[0]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A48[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A48[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L47[1] path=cross:RET/S49/A48[1]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A48[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A48[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L47[2] path=cross:RET/S49/A48[2]/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
