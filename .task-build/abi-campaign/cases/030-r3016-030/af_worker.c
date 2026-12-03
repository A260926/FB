/* AUTO-GENERATED two-direction oracle worker for case r3016-030. */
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

static ffi_type *af_ffi_S4_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S4 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S4_el };

static ffi_type *af_ffi_S8_el[] = {
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S8 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S8_el };

static ffi_type *af_ffi_S11_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S11 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S11_el };

static ffi_type *af_ffi_S15_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S15 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S15_el };

static ffi_type *af_ffi_S20_el[] = {
    &af_ffi_S11,
    &af_ffi_S15,
    &af_ffi_S15,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S20 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S20_el };

static ffi_type *af_ffi_S30_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S30 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S30_el };

static ffi_type *af_ffi_S34_el[] = {
    &ffi_type_float,
    &af_ffi_S30,
    &af_ffi_S30,
    &ffi_type_float,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S34 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S34_el };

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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8) {
    af_R_t af_r;
    af_r = (uint16_t)((p_P3.f_S11.f_A10[3]) + (1));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_L1, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A3[0], &af_b, 2); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L5, &af_b, 8); }
    { uint64_t af_b = 0x0000000041420000ULL; memcpy(&(*dst).f_L6, &af_b, 4); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_L7, &af_b, 2); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S11.f_A10[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S11.f_A10[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S11.f_A10[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_S11.f_A10[3], &af_b, 1); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_A16[0].f_L12, &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A16[0].f_L13, &af_b, 8); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A16[0].f_L14, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A16[1].f_L12, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A16[1].f_L13, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A16[1].f_L14, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_L17, &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_L18, &af_b, 1); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_L19, &af_b, 4); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x4030000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_A25[0], &af_b, 4); }
    { uint64_t af_b = 0x3fd0000000000000ULL; memcpy(&(*dst).f_A31[0].f_L26, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A31[0].f_L27, &af_b, 8); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A31[0].f_A29[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A31[0].f_A29[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A31[0].f_A29[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A31[0].f_A29[3], &af_b, 4); }
    { uint64_t af_b = 0xc000000000000000ULL; memcpy(&(*dst).f_A31[1].f_L26, &af_b, 8); }
    { uint64_t af_b = 0xbfe0000000000000ULL; memcpy(&(*dst).f_A31[1].f_L27, &af_b, 8); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A31[1].f_A29[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A31[1].f_A29[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A31[1].f_A29[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A31[1].f_A29[3], &af_b, 4); }
    { uint64_t af_b = 0x0000000042c80000ULL; memcpy(&(*dst).f_L32, &af_b, 4); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_L33, &af_b, 2); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst), &af_b, 8); }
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
    printf("AFCASE r3016-030\n");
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
    af_argtypes[0] = &ffi_type_double;
    af_argtypes[1] = &af_ffi_S4;
    af_argtypes[2] = &af_ffi_S8;
    af_argtypes[3] = &af_ffi_S20;
    af_argtypes[4] = &ffi_type_sint32;
    af_argtypes[5] = &ffi_type_sint32;
    af_argtypes[6] = &ffi_type_double;
    af_argtypes[7] = &af_ffi_S34;
    af_argtypes[8] = &ffi_type_uint64;
    af_argtypes[9] = NULL;
    ffi_type *af_rtype = &ffi_type_uint16;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir, 2); memcpy(&af_w, &af_exp, 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L36 path=RET/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wc_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 8); memcpy(&af_w, &af_wc_P1.v.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A3[0], 2); memcpy(&af_w, &af_wc_P1.v.f_A3[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0] path=P1/S4/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L5, 8); memcpy(&af_w, &af_wc_P2.v.f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P2/S8/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L6, 4); memcpy(&af_w, &af_wc_P2.v.f_L6, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=P2/S8/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L7, 2); memcpy(&af_w, &af_wc_P2.v.f_L7, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P2/S8/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S11.f_A10[0], 1); memcpy(&af_w, &af_wc_P3.v.f_S11.f_A10[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=P3/S20/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S11.f_A10[1], 1); memcpy(&af_w, &af_wc_P3.v.f_S11.f_A10[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=P3/S20/S11/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S11.f_A10[2], 1); memcpy(&af_w, &af_wc_P3.v.f_S11.f_A10[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2] path=P3/S20/S11/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S11.f_A10[3], 1); memcpy(&af_w, &af_wc_P3.v.f_S11.f_A10[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[3] path=P3/S20/S11/A10[3]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[0].f_L12, 8); memcpy(&af_w, &af_wc_P3.v.f_A16[0].f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0] path=P3/S20/A16[0]/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[0].f_L13, 8); memcpy(&af_w, &af_wc_P3.v.f_A16[0].f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=P3/S20/A16[0]/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[0].f_L14, 4); memcpy(&af_w, &af_wc_P3.v.f_A16[0].f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=P3/S20/A16[0]/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[1].f_L12, 8); memcpy(&af_w, &af_wc_P3.v.f_A16[1].f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1] path=P3/S20/A16[1]/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[1].f_L13, 8); memcpy(&af_w, &af_wc_P3.v.f_A16[1].f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[1] path=P3/S20/A16[1]/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[1].f_L14, 4); memcpy(&af_w, &af_wc_P3.v.f_A16[1].f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=P3/S20/A16[1]/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L17, 1); memcpy(&af_w, &af_wc_P3.v.f_L17, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P3/S20/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L18, 1); memcpy(&af_w, &af_wc_P3.v.f_L18, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=P3/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L19, 4); memcpy(&af_w, &af_wc_P3.v.f_L19, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=P3/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wc_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P4/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 4); memcpy(&af_w, &af_wc_P5.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=P5/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 8); memcpy(&af_w, &af_wc_P6.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=P6/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A25[0], 4); memcpy(&af_w, &af_wc_P7.v.f_A25[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0] path=P7/S34/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_L26, 8); memcpy(&af_w, &af_wc_P7.v.f_A31[0].f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=P7/S34/A31[0]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_L27, 8); memcpy(&af_w, &af_wc_P7.v.f_A31[0].f_L27, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0] path=P7/S34/A31[0]/S30/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_A29[0], 4); memcpy(&af_w, &af_wc_P7.v.f_A31[0].f_A29[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0][0] path=P7/S34/A31[0]/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_A29[1], 4); memcpy(&af_w, &af_wc_P7.v.f_A31[0].f_A29[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0][1] path=P7/S34/A31[0]/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_A29[2], 4); memcpy(&af_w, &af_wc_P7.v.f_A31[0].f_A29[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0][2] path=P7/S34/A31[0]/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_A29[3], 4); memcpy(&af_w, &af_wc_P7.v.f_A31[0].f_A29[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0][3] path=P7/S34/A31[0]/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_L26, 8); memcpy(&af_w, &af_wc_P7.v.f_A31[1].f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[1] path=P7/S34/A31[1]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_L27, 8); memcpy(&af_w, &af_wc_P7.v.f_A31[1].f_L27, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[1] path=P7/S34/A31[1]/S30/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_A29[0], 4); memcpy(&af_w, &af_wc_P7.v.f_A31[1].f_A29[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1][0] path=P7/S34/A31[1]/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_A29[1], 4); memcpy(&af_w, &af_wc_P7.v.f_A31[1].f_A29[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1][1] path=P7/S34/A31[1]/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_A29[2], 4); memcpy(&af_w, &af_wc_P7.v.f_A31[1].f_A29[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1][2] path=P7/S34/A31[1]/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_A29[3], 4); memcpy(&af_w, &af_wc_P7.v.f_A31[1].f_A29[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1][3] path=P7/S34/A31[1]/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L32, 4); memcpy(&af_w, &af_wc_P7.v.f_L32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P7/S34/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L33, 2); memcpy(&af_w, &af_wc_P7.v.f_L33, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P7/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 8); memcpy(&af_w, &af_wc_P8.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P8/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L1, 8); memcpy(&af_w, &af_wp_P1.v.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A3[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A3[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0] path=preserve:P1/S4/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L5, 8); memcpy(&af_w, &af_wp_P2.v.f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P2/S8/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L6, 4); memcpy(&af_w, &af_wp_P2.v.f_L6, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=preserve:P2/S8/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L7, 2); memcpy(&af_w, &af_wp_P2.v.f_L7, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P2/S8/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S11.f_A10[0], 1); memcpy(&af_w, &af_wp_P3.v.f_S11.f_A10[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=preserve:P3/S20/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S11.f_A10[1], 1); memcpy(&af_w, &af_wp_P3.v.f_S11.f_A10[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=preserve:P3/S20/S11/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S11.f_A10[2], 1); memcpy(&af_w, &af_wp_P3.v.f_S11.f_A10[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2] path=preserve:P3/S20/S11/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S11.f_A10[3], 1); memcpy(&af_w, &af_wp_P3.v.f_S11.f_A10[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[3] path=preserve:P3/S20/S11/A10[3]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A16[0].f_L12, 8); memcpy(&af_w, &af_wp_P3.v.f_A16[0].f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0] path=preserve:P3/S20/A16[0]/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A16[0].f_L13, 8); memcpy(&af_w, &af_wp_P3.v.f_A16[0].f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=preserve:P3/S20/A16[0]/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A16[0].f_L14, 4); memcpy(&af_w, &af_wp_P3.v.f_A16[0].f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[0] path=preserve:P3/S20/A16[0]/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A16[1].f_L12, 8); memcpy(&af_w, &af_wp_P3.v.f_A16[1].f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1] path=preserve:P3/S20/A16[1]/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A16[1].f_L13, 8); memcpy(&af_w, &af_wp_P3.v.f_A16[1].f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[1] path=preserve:P3/S20/A16[1]/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A16[1].f_L14, 4); memcpy(&af_w, &af_wp_P3.v.f_A16[1].f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14[1] path=preserve:P3/S20/A16[1]/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L17, 1); memcpy(&af_w, &af_wp_P3.v.f_L17, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P3/S20/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L18, 1); memcpy(&af_w, &af_wp_P3.v.f_L18, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=preserve:P3/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L19, 4); memcpy(&af_w, &af_wp_P3.v.f_L19, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=preserve:P3/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P4/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v, 4); memcpy(&af_w, &af_wp_P5.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=preserve:P5/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v, 8); memcpy(&af_w, &af_wp_P6.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=preserve:P6/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A25[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A25[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0] path=preserve:P7/S34/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[0].f_L26, 8); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=preserve:P7/S34/A31[0]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[0].f_L27, 8); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_L27, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0] path=preserve:P7/S34/A31[0]/S30/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[0].f_A29[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_A29[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0][0] path=preserve:P7/S34/A31[0]/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[0].f_A29[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_A29[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0][1] path=preserve:P7/S34/A31[0]/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[0].f_A29[2], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_A29[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0][2] path=preserve:P7/S34/A31[0]/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[0].f_A29[3], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_A29[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0][3] path=preserve:P7/S34/A31[0]/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[1].f_L26, 8); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_L26, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[1] path=preserve:P7/S34/A31[1]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[1].f_L27, 8); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_L27, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[1] path=preserve:P7/S34/A31[1]/S30/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[1].f_A29[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_A29[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1][0] path=preserve:P7/S34/A31[1]/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[1].f_A29[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_A29[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1][1] path=preserve:P7/S34/A31[1]/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[1].f_A29[2], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_A29[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1][2] path=preserve:P7/S34/A31[1]/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_A31[1].f_A29[3], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_A29[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1][3] path=preserve:P7/S34/A31[1]/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_L32, 4); memcpy(&af_w, &af_wp_P7.v.f_L32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P7/S34/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v.f_L33, 2); memcpy(&af_w, &af_wp_P7.v.f_L33, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P7/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v, 8); memcpy(&af_w, &af_wp_P8.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P8/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 2); memcpy(&af_w, &af_exp, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L36 path=RET/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wl_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 8); memcpy(&af_w, &af_wl_P1.v.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A3[0], 2); memcpy(&af_w, &af_wl_P1.v.f_A3[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0] path=P1/S4/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L5, 8); memcpy(&af_w, &af_wl_P2.v.f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P2/S8/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L6, 4); memcpy(&af_w, &af_wl_P2.v.f_L6, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=P2/S8/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L7, 2); memcpy(&af_w, &af_wl_P2.v.f_L7, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P2/S8/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S11.f_A10[0], 1); memcpy(&af_w, &af_wl_P3.v.f_S11.f_A10[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=P3/S20/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S11.f_A10[1], 1); memcpy(&af_w, &af_wl_P3.v.f_S11.f_A10[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=P3/S20/S11/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S11.f_A10[2], 1); memcpy(&af_w, &af_wl_P3.v.f_S11.f_A10[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2] path=P3/S20/S11/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S11.f_A10[3], 1); memcpy(&af_w, &af_wl_P3.v.f_S11.f_A10[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[3] path=P3/S20/S11/A10[3]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[0].f_L12, 8); memcpy(&af_w, &af_wl_P3.v.f_A16[0].f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0] path=P3/S20/A16[0]/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[0].f_L13, 8); memcpy(&af_w, &af_wl_P3.v.f_A16[0].f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=P3/S20/A16[0]/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[0].f_L14, 4); memcpy(&af_w, &af_wl_P3.v.f_A16[0].f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=P3/S20/A16[0]/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[1].f_L12, 8); memcpy(&af_w, &af_wl_P3.v.f_A16[1].f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1] path=P3/S20/A16[1]/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[1].f_L13, 8); memcpy(&af_w, &af_wl_P3.v.f_A16[1].f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[1] path=P3/S20/A16[1]/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[1].f_L14, 4); memcpy(&af_w, &af_wl_P3.v.f_A16[1].f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=P3/S20/A16[1]/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L17, 1); memcpy(&af_w, &af_wl_P3.v.f_L17, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P3/S20/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L18, 1); memcpy(&af_w, &af_wl_P3.v.f_L18, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=P3/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L19, 4); memcpy(&af_w, &af_wl_P3.v.f_L19, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=P3/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wl_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P4/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 4); memcpy(&af_w, &af_wl_P5.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=P5/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 8); memcpy(&af_w, &af_wl_P6.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=P6/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A25[0], 4); memcpy(&af_w, &af_wl_P7.v.f_A25[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0] path=P7/S34/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_L26, 8); memcpy(&af_w, &af_wl_P7.v.f_A31[0].f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=P7/S34/A31[0]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_L27, 8); memcpy(&af_w, &af_wl_P7.v.f_A31[0].f_L27, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0] path=P7/S34/A31[0]/S30/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_A29[0], 4); memcpy(&af_w, &af_wl_P7.v.f_A31[0].f_A29[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0][0] path=P7/S34/A31[0]/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_A29[1], 4); memcpy(&af_w, &af_wl_P7.v.f_A31[0].f_A29[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0][1] path=P7/S34/A31[0]/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_A29[2], 4); memcpy(&af_w, &af_wl_P7.v.f_A31[0].f_A29[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0][2] path=P7/S34/A31[0]/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[0].f_A29[3], 4); memcpy(&af_w, &af_wl_P7.v.f_A31[0].f_A29[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0][3] path=P7/S34/A31[0]/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_L26, 8); memcpy(&af_w, &af_wl_P7.v.f_A31[1].f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[1] path=P7/S34/A31[1]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_L27, 8); memcpy(&af_w, &af_wl_P7.v.f_A31[1].f_L27, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[1] path=P7/S34/A31[1]/S30/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_A29[0], 4); memcpy(&af_w, &af_wl_P7.v.f_A31[1].f_A29[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1][0] path=P7/S34/A31[1]/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_A29[1], 4); memcpy(&af_w, &af_wl_P7.v.f_A31[1].f_A29[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1][1] path=P7/S34/A31[1]/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_A29[2], 4); memcpy(&af_w, &af_wl_P7.v.f_A31[1].f_A29[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1][2] path=P7/S34/A31[1]/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_A31[1].f_A29[3], 4); memcpy(&af_w, &af_wl_P7.v.f_A31[1].f_A29[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1][3] path=P7/S34/A31[1]/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L32, 4); memcpy(&af_w, &af_wl_P7.v.f_L32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P7/S34/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7.f_L33, 2); memcpy(&af_w, &af_wl_P7.v.f_L33, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P7/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 8); memcpy(&af_w, &af_wl_P8.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P8/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L1, 8); memcpy(&af_w, &af_wp_P1.v.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/S4/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A3[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A3[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0] path=preserve-closure:P1/S4/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L5, 8); memcpy(&af_w, &af_wp_P2.v.f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P2/S8/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L6, 4); memcpy(&af_w, &af_wp_P2.v.f_L6, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=preserve-closure:P2/S8/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L7, 2); memcpy(&af_w, &af_wp_P2.v.f_L7, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P2/S8/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S11.f_A10[0], 1); memcpy(&af_w, &af_wp_P3.v.f_S11.f_A10[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=preserve-closure:P3/S20/S11/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S11.f_A10[1], 1); memcpy(&af_w, &af_wp_P3.v.f_S11.f_A10[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=preserve-closure:P3/S20/S11/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S11.f_A10[2], 1); memcpy(&af_w, &af_wp_P3.v.f_S11.f_A10[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2] path=preserve-closure:P3/S20/S11/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S11.f_A10[3], 1); memcpy(&af_w, &af_wp_P3.v.f_S11.f_A10[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[3] path=preserve-closure:P3/S20/S11/A10[3]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A16[0].f_L12, 8); memcpy(&af_w, &af_wp_P3.v.f_A16[0].f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0] path=preserve-closure:P3/S20/A16[0]/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A16[0].f_L13, 8); memcpy(&af_w, &af_wp_P3.v.f_A16[0].f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=preserve-closure:P3/S20/A16[0]/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A16[0].f_L14, 4); memcpy(&af_w, &af_wp_P3.v.f_A16[0].f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[0] path=preserve-closure:P3/S20/A16[0]/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A16[1].f_L12, 8); memcpy(&af_w, &af_wp_P3.v.f_A16[1].f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1] path=preserve-closure:P3/S20/A16[1]/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A16[1].f_L13, 8); memcpy(&af_w, &af_wp_P3.v.f_A16[1].f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[1] path=preserve-closure:P3/S20/A16[1]/S15/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A16[1].f_L14, 4); memcpy(&af_w, &af_wp_P3.v.f_A16[1].f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14[1] path=preserve-closure:P3/S20/A16[1]/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L17, 1); memcpy(&af_w, &af_wp_P3.v.f_L17, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P3/S20/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L18, 1); memcpy(&af_w, &af_wp_P3.v.f_L18, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=preserve-closure:P3/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L19, 4); memcpy(&af_w, &af_wp_P3.v.f_L19, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=preserve-closure:P3/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P4/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v, 4); memcpy(&af_w, &af_wp_P5.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=preserve-closure:P5/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v, 8); memcpy(&af_w, &af_wp_P6.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=preserve-closure:P6/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A25[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A25[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0] path=preserve-closure:P7/S34/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[0].f_L26, 8); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=preserve-closure:P7/S34/A31[0]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[0].f_L27, 8); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_L27, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0] path=preserve-closure:P7/S34/A31[0]/S30/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[0].f_A29[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_A29[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0][0] path=preserve-closure:P7/S34/A31[0]/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[0].f_A29[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_A29[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0][1] path=preserve-closure:P7/S34/A31[0]/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[0].f_A29[2], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_A29[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0][2] path=preserve-closure:P7/S34/A31[0]/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[0].f_A29[3], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[0].f_A29[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0][3] path=preserve-closure:P7/S34/A31[0]/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[1].f_L26, 8); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_L26, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[1] path=preserve-closure:P7/S34/A31[1]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[1].f_L27, 8); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_L27, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[1] path=preserve-closure:P7/S34/A31[1]/S30/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[1].f_A29[0], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_A29[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1][0] path=preserve-closure:P7/S34/A31[1]/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[1].f_A29[1], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_A29[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1][1] path=preserve-closure:P7/S34/A31[1]/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[1].f_A29[2], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_A29[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1][2] path=preserve-closure:P7/S34/A31[1]/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_A31[1].f_A29[3], 4); memcpy(&af_w, &af_wp_P7.v.f_A31[1].f_A29[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1][3] path=preserve-closure:P7/S34/A31[1]/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_L32, 4); memcpy(&af_w, &af_wp_P7.v.f_L32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P7/S34/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v.f_L33, 2); memcpy(&af_w, &af_wp_P7.v.f_L33, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P7/S34/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v, 8); memcpy(&af_w, &af_wp_P8.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P8/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v, 2); memcpy(&af_w, &af_exp, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L36 path=RET/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 2); memcpy(&af_w, &af_rc_cl.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L36 path=cross:RET/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
