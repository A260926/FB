/* AUTO-GENERATED two-direction oracle worker for case r12345-023. */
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

static ffi_type *af_ffi_S3_el[] = {
    &ffi_type_float,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S3 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S3_el };

static ffi_type *af_ffi_S13_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S13 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S13_el };

static ffi_type *af_ffi_S18_el[] = {
    &ffi_type_uint16,
    &ffi_type_double,
    &af_ffi_S13,
    &af_ffi_S13,
    &af_ffi_S13,
    &af_ffi_S13,
    &ffi_type_uint16,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S18 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S18_el };

static ffi_type *af_ffi_S22_el[] = {
    &ffi_type_sint8,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S22 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S22_el };

static ffi_type *af_ffi_S34_el[] = {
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
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S34 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S34_el };

static void af_emit_ffi_layout(void) {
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    af_R_t af_r;
    af_r.f_A25[0] = (uint64_t)(p_P3.f_A14[1].f_A10[1]);
    af_r.f_A25[1] = (uint64_t)(p_P3.f_A14[0].f_A10[2]);
    af_r.f_A25[2] = (uint64_t)((p_P3.f_A14[3].f_A10[2]) + (p_P3.f_A14[2].f_A10[1]));
    af_r.f_A27[0] = (double)(p_P3.f_A14[3].f_A10[0]);
    af_r.f_A27[1] = (double)((p_P3.f_A16[0]) + (2));
    af_r.f_L28 = (uint64_t)((p_P2) + (p_P6));
    af_r.f_L29 = (double)(p_P3.f_A14[2].f_A10[0]);
    af_r.f_A31[0] = (float)(p_P3.f_A14[3].f_L11);
    af_r.f_A31[1] = (float)((p_P6) + (1));
    af_r.f_A31[2] = (float)(p_P3.f_A14[1].f_A10[0]);
    af_r.f_A31[3] = (float)(p_P6);
    af_r.f_A33[0] = (int32_t)((p_P3.f_A14[0].f_A10[2]) + (p_P3.f_A14[3].f_A10[2]));
    af_r.f_A33[1] = (int32_t)((p_P3.f_A14[0].f_A10[1]) + (3));
    af_r.f_A33[2] = (int32_t)((p_P3.f_A14[2].f_A10[2]) + (3));
    af_r.f_A33[3] = (int32_t)(p_P3.f_A14[1].f_L11);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_L1, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L2, &af_b, 2); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_A6[0], &af_b, 2); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_A8[0], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A14[0].f_A10[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_A14[0].f_A10[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_A14[0].f_A10[2], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A14[0].f_L11, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A14[0].f_L12, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A14[1].f_A10[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_A14[1].f_A10[1], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_A14[1].f_A10[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_A14[1].f_L11, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A14[1].f_L12, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_A14[2].f_A10[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A14[2].f_A10[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_A14[2].f_A10[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_A14[2].f_L11, &af_b, 2); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A14[2].f_L12, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_A14[3].f_A10[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A14[3].f_A10[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A14[3].f_A10[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_A14[3].f_L11, &af_b, 2); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A14[3].f_L12, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_A16[0], &af_b, 2); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_L17, &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_L20, &af_b, 1); }
    { uint64_t af_b = 0x4059000000000000ULL; memcpy(&(*dst).f_L21, &af_b, 8); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst), &af_b, 1); }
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
    printf("AFCASE r12345-023\n");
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
    af_argtypes[0] = &ffi_type_sint8;
    af_argtypes[1] = &af_ffi_S3;
    af_argtypes[2] = &ffi_type_uint64;
    af_argtypes[3] = &af_ffi_S18;
    af_argtypes[4] = &ffi_type_sint8;
    af_argtypes[5] = &af_ffi_S22;
    af_argtypes[6] = &ffi_type_sint8;
    af_argtypes[7] = NULL;
    ffi_type *af_rtype = &af_ffi_S34;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A25[0], 8); memcpy(&af_w, &af_exp.f_A25[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L24[0] path=RET/S34/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A25[1], 8); memcpy(&af_w, &af_exp.f_A25[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L24[1] path=RET/S34/A25[1]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A25[2], 8); memcpy(&af_w, &af_exp.f_A25[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L24[2] path=RET/S34/A25[2]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A27[0], 8); memcpy(&af_w, &af_exp.f_A27[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L26[0] path=RET/S34/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A27[1], 8); memcpy(&af_w, &af_exp.f_A27[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L26[1] path=RET/S34/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L28, 8); memcpy(&af_w, &af_exp.f_L28, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L28 path=RET/S34/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L29, 8); memcpy(&af_w, &af_exp.f_L29, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L29 path=RET/S34/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A31[0], 4); memcpy(&af_w, &af_exp.f_A31[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L30[0] path=RET/S34/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A31[1], 4); memcpy(&af_w, &af_exp.f_A31[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L30[1] path=RET/S34/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A31[2], 4); memcpy(&af_w, &af_exp.f_A31[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L30[2] path=RET/S34/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A31[3], 4); memcpy(&af_w, &af_exp.f_A31[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L30[3] path=RET/S34/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A33[0], 4); memcpy(&af_w, &af_exp.f_A33[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L32[0] path=RET/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A33[1], 4); memcpy(&af_w, &af_exp.f_A33[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L32[1] path=RET/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A33[2], 4); memcpy(&af_w, &af_exp.f_A33[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L32[2] path=RET/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A33[3], 4); memcpy(&af_w, &af_exp.f_A33[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L32[3] path=RET/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 1); memcpy(&af_w, &af_wc_P0.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 4); memcpy(&af_w, &af_wc_P1.v.f_L1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/S3/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L2, 2); memcpy(&af_w, &af_wc_P1.v.f_L2, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P1/S3/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 8); memcpy(&af_w, &af_wc_P2.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P2/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A6[0], 2); memcpy(&af_w, &af_wc_P3.v.f_A6[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P3/S18/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A8[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A8[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[0] path=P3/S18/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_A10[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[0].f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0][0] path=P3/S18/A14[0]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_A10[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[0].f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0][1] path=P3/S18/A14[0]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_A10[2], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[0].f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0][2] path=P3/S18/A14[0]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_L11, 2); memcpy(&af_w, &af_wc_P3.v.f_A14[0].f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=P3/S18/A14[0]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_L12, 4); memcpy(&af_w, &af_wc_P3.v.f_A14[0].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0] path=P3/S18/A14[0]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_A10[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[1].f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1][0] path=P3/S18/A14[1]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_A10[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[1].f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1][1] path=P3/S18/A14[1]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_A10[2], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[1].f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1][2] path=P3/S18/A14[1]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_L11, 2); memcpy(&af_w, &af_wc_P3.v.f_A14[1].f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=P3/S18/A14[1]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_L12, 4); memcpy(&af_w, &af_wc_P3.v.f_A14[1].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1] path=P3/S18/A14[1]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_A10[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[2].f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2][0] path=P3/S18/A14[2]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_A10[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[2].f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2][1] path=P3/S18/A14[2]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_A10[2], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[2].f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2][2] path=P3/S18/A14[2]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_L11, 2); memcpy(&af_w, &af_wc_P3.v.f_A14[2].f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[2] path=P3/S18/A14[2]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_L12, 4); memcpy(&af_w, &af_wc_P3.v.f_A14[2].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[2] path=P3/S18/A14[2]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_A10[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[3].f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[3][0] path=P3/S18/A14[3]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_A10[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[3].f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[3][1] path=P3/S18/A14[3]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_A10[2], 8); memcpy(&af_w, &af_wc_P3.v.f_A14[3].f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[3][2] path=P3/S18/A14[3]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_L11, 2); memcpy(&af_w, &af_wc_P3.v.f_A14[3].f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[3] path=P3/S18/A14[3]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_L12, 4); memcpy(&af_w, &af_wc_P3.v.f_A14[3].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[3] path=P3/S18/A14[3]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[0], 2); memcpy(&af_w, &af_wc_P3.v.f_A16[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[0] path=P3/S18/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L17, 8); memcpy(&af_w, &af_wc_P3.v.f_L17, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P3/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 1); memcpy(&af_w, &af_wc_P4.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=P4/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L20, 1); memcpy(&af_w, &af_wc_P5.v.f_L20, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=P5/S22/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L21, 8); memcpy(&af_w, &af_wc_P5.v.f_L21, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P5/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 1); memcpy(&af_w, &af_wc_P6.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=P6/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 1); memcpy(&af_w, &af_wp_P0.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L1, 4); memcpy(&af_w, &af_wp_P1.v.f_L1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/S3/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L2, 2); memcpy(&af_w, &af_wp_P1.v.f_L2, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P1/S3/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 8); memcpy(&af_w, &af_wp_P2.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P2/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A6[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A6[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P3/S18/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A8[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A8[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[0] path=preserve:P3/S18/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[0].f_A10[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0][0] path=preserve:P3/S18/A14[0]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[0].f_A10[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0][1] path=preserve:P3/S18/A14[0]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[0].f_A10[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0][2] path=preserve:P3/S18/A14[0]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[0].f_L11, 2); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=preserve:P3/S18/A14[0]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[0].f_L12, 4); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0] path=preserve:P3/S18/A14[0]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[1].f_A10[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1][0] path=preserve:P3/S18/A14[1]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[1].f_A10[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1][1] path=preserve:P3/S18/A14[1]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[1].f_A10[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1][2] path=preserve:P3/S18/A14[1]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[1].f_L11, 2); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[1] path=preserve:P3/S18/A14[1]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[1].f_L12, 4); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1] path=preserve:P3/S18/A14[1]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[2].f_A10[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2][0] path=preserve:P3/S18/A14[2]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[2].f_A10[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2][1] path=preserve:P3/S18/A14[2]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[2].f_A10[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2][2] path=preserve:P3/S18/A14[2]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[2].f_L11, 2); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[2] path=preserve:P3/S18/A14[2]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[2].f_L12, 4); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[2] path=preserve:P3/S18/A14[2]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[3].f_A10[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[3][0] path=preserve:P3/S18/A14[3]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[3].f_A10[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[3][1] path=preserve:P3/S18/A14[3]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[3].f_A10[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[3][2] path=preserve:P3/S18/A14[3]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[3].f_L11, 2); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[3] path=preserve:P3/S18/A14[3]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[3].f_L12, 4); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_L12, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[3] path=preserve:P3/S18/A14[3]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A16[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A16[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15[0] path=preserve:P3/S18/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L17, 8); memcpy(&af_w, &af_wp_P3.v.f_L17, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P3/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 1); memcpy(&af_w, &af_wp_P4.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=preserve:P4/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L20, 1); memcpy(&af_w, &af_wp_P5.v.f_L20, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=preserve:P5/S22/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L21, 8); memcpy(&af_w, &af_wp_P5.v.f_L21, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P5/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v, 1); memcpy(&af_w, &af_wp_P6.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=preserve:P6/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A25[0], 8); memcpy(&af_w, &af_exp.f_A25[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L24[0] path=RET/S34/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A25[1], 8); memcpy(&af_w, &af_exp.f_A25[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L24[1] path=RET/S34/A25[1]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A25[2], 8); memcpy(&af_w, &af_exp.f_A25[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L24[2] path=RET/S34/A25[2]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A27[0], 8); memcpy(&af_w, &af_exp.f_A27[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L26[0] path=RET/S34/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A27[1], 8); memcpy(&af_w, &af_exp.f_A27[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L26[1] path=RET/S34/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L28, 8); memcpy(&af_w, &af_exp.f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L28 path=RET/S34/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L29, 8); memcpy(&af_w, &af_exp.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L29 path=RET/S34/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A31[0], 4); memcpy(&af_w, &af_exp.f_A31[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L30[0] path=RET/S34/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A31[1], 4); memcpy(&af_w, &af_exp.f_A31[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L30[1] path=RET/S34/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A31[2], 4); memcpy(&af_w, &af_exp.f_A31[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L30[2] path=RET/S34/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A31[3], 4); memcpy(&af_w, &af_exp.f_A31[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L30[3] path=RET/S34/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A33[0], 4); memcpy(&af_w, &af_exp.f_A33[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L32[0] path=RET/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A33[1], 4); memcpy(&af_w, &af_exp.f_A33[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L32[1] path=RET/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A33[2], 4); memcpy(&af_w, &af_exp.f_A33[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L32[2] path=RET/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A33[3], 4); memcpy(&af_w, &af_exp.f_A33[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L32[3] path=RET/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 1); memcpy(&af_w, &af_wl_P0.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 4); memcpy(&af_w, &af_wl_P1.v.f_L1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/S3/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L2, 2); memcpy(&af_w, &af_wl_P1.v.f_L2, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P1/S3/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 8); memcpy(&af_w, &af_wl_P2.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P2/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A6[0], 2); memcpy(&af_w, &af_wl_P3.v.f_A6[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P3/S18/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A8[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A8[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[0] path=P3/S18/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_A10[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[0].f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0][0] path=P3/S18/A14[0]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_A10[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[0].f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0][1] path=P3/S18/A14[0]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_A10[2], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[0].f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0][2] path=P3/S18/A14[0]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_L11, 2); memcpy(&af_w, &af_wl_P3.v.f_A14[0].f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=P3/S18/A14[0]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0].f_L12, 4); memcpy(&af_w, &af_wl_P3.v.f_A14[0].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0] path=P3/S18/A14[0]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_A10[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[1].f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1][0] path=P3/S18/A14[1]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_A10[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[1].f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1][1] path=P3/S18/A14[1]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_A10[2], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[1].f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1][2] path=P3/S18/A14[1]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_L11, 2); memcpy(&af_w, &af_wl_P3.v.f_A14[1].f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=P3/S18/A14[1]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1].f_L12, 4); memcpy(&af_w, &af_wl_P3.v.f_A14[1].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1] path=P3/S18/A14[1]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_A10[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[2].f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2][0] path=P3/S18/A14[2]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_A10[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[2].f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2][1] path=P3/S18/A14[2]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_A10[2], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[2].f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2][2] path=P3/S18/A14[2]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_L11, 2); memcpy(&af_w, &af_wl_P3.v.f_A14[2].f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[2] path=P3/S18/A14[2]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2].f_L12, 4); memcpy(&af_w, &af_wl_P3.v.f_A14[2].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[2] path=P3/S18/A14[2]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_A10[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[3].f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[3][0] path=P3/S18/A14[3]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_A10[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[3].f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[3][1] path=P3/S18/A14[3]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_A10[2], 8); memcpy(&af_w, &af_wl_P3.v.f_A14[3].f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[3][2] path=P3/S18/A14[3]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_L11, 2); memcpy(&af_w, &af_wl_P3.v.f_A14[3].f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[3] path=P3/S18/A14[3]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[3].f_L12, 4); memcpy(&af_w, &af_wl_P3.v.f_A14[3].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[3] path=P3/S18/A14[3]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A16[0], 2); memcpy(&af_w, &af_wl_P3.v.f_A16[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[0] path=P3/S18/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L17, 8); memcpy(&af_w, &af_wl_P3.v.f_L17, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P3/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 1); memcpy(&af_w, &af_wl_P4.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=P4/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L20, 1); memcpy(&af_w, &af_wl_P5.v.f_L20, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=P5/S22/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L21, 8); memcpy(&af_w, &af_wl_P5.v.f_L21, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P5/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6, 1); memcpy(&af_w, &af_wl_P6.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=P6/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 1); memcpy(&af_w, &af_wp_P0.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L1, 4); memcpy(&af_w, &af_wp_P1.v.f_L1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/S3/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L2, 2); memcpy(&af_w, &af_wp_P1.v.f_L2, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P1/S3/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 8); memcpy(&af_w, &af_wp_P2.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P2/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A6[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A6[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P3/S18/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A8[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A8[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[0] path=preserve-closure:P3/S18/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[0].f_A10[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0][0] path=preserve-closure:P3/S18/A14[0]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[0].f_A10[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0][1] path=preserve-closure:P3/S18/A14[0]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[0].f_A10[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0][2] path=preserve-closure:P3/S18/A14[0]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[0].f_L11, 2); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=preserve-closure:P3/S18/A14[0]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[0].f_L12, 4); memcpy(&af_w, &af_wp_P3.v.f_A14[0].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0] path=preserve-closure:P3/S18/A14[0]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[1].f_A10[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1][0] path=preserve-closure:P3/S18/A14[1]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[1].f_A10[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1][1] path=preserve-closure:P3/S18/A14[1]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[1].f_A10[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1][2] path=preserve-closure:P3/S18/A14[1]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[1].f_L11, 2); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[1] path=preserve-closure:P3/S18/A14[1]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[1].f_L12, 4); memcpy(&af_w, &af_wp_P3.v.f_A14[1].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1] path=preserve-closure:P3/S18/A14[1]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[2].f_A10[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2][0] path=preserve-closure:P3/S18/A14[2]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[2].f_A10[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2][1] path=preserve-closure:P3/S18/A14[2]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[2].f_A10[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2][2] path=preserve-closure:P3/S18/A14[2]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[2].f_L11, 2); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[2] path=preserve-closure:P3/S18/A14[2]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[2].f_L12, 4); memcpy(&af_w, &af_wp_P3.v.f_A14[2].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[2] path=preserve-closure:P3/S18/A14[2]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[3].f_A10[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[3][0] path=preserve-closure:P3/S18/A14[3]/S13/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[3].f_A10[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[3][1] path=preserve-closure:P3/S18/A14[3]/S13/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[3].f_A10[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[3][2] path=preserve-closure:P3/S18/A14[3]/S13/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[3].f_L11, 2); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[3] path=preserve-closure:P3/S18/A14[3]/S13/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[3].f_L12, 4); memcpy(&af_w, &af_wp_P3.v.f_A14[3].f_L12, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[3] path=preserve-closure:P3/S18/A14[3]/S13/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A16[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A16[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15[0] path=preserve-closure:P3/S18/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L17, 8); memcpy(&af_w, &af_wp_P3.v.f_L17, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P3/S18/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 1); memcpy(&af_w, &af_wp_P4.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=preserve-closure:P4/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L20, 1); memcpy(&af_w, &af_wp_P5.v.f_L20, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=preserve-closure:P5/S22/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L21, 8); memcpy(&af_w, &af_wp_P5.v.f_L21, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P5/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v, 1); memcpy(&af_w, &af_wp_P6.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=preserve-closure:P6/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A25[0], 8); memcpy(&af_w, &af_exp.f_A25[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L24[0] path=RET/S34/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A25[1], 8); memcpy(&af_w, &af_exp.f_A25[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L24[1] path=RET/S34/A25[1]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A25[2], 8); memcpy(&af_w, &af_exp.f_A25[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L24[2] path=RET/S34/A25[2]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A27[0], 8); memcpy(&af_w, &af_exp.f_A27[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L26[0] path=RET/S34/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A27[1], 8); memcpy(&af_w, &af_exp.f_A27[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L26[1] path=RET/S34/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L28, 8); memcpy(&af_w, &af_exp.f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L28 path=RET/S34/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L29, 8); memcpy(&af_w, &af_exp.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L29 path=RET/S34/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A31[0], 4); memcpy(&af_w, &af_exp.f_A31[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L30[0] path=RET/S34/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A31[1], 4); memcpy(&af_w, &af_exp.f_A31[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L30[1] path=RET/S34/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A31[2], 4); memcpy(&af_w, &af_exp.f_A31[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L30[2] path=RET/S34/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A31[3], 4); memcpy(&af_w, &af_exp.f_A31[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L30[3] path=RET/S34/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A33[0], 4); memcpy(&af_w, &af_exp.f_A33[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L32[0] path=RET/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A33[1], 4); memcpy(&af_w, &af_exp.f_A33[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L32[1] path=RET/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A33[2], 4); memcpy(&af_w, &af_exp.f_A33[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L32[2] path=RET/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A33[3], 4); memcpy(&af_w, &af_exp.f_A33[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L32[3] path=RET/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A25[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A25[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L24[0] path=cross:RET/S34/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A25[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A25[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L24[1] path=cross:RET/S34/A25[1]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A25[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A25[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L24[2] path=cross:RET/S34/A25[2]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A27[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A27[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L26[0] path=cross:RET/S34/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A27[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A27[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L26[1] path=cross:RET/S34/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L28, 8); memcpy(&af_w, &af_rc_cl.v.f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L28 path=cross:RET/S34/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L29, 8); memcpy(&af_w, &af_rc_cl.v.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L29 path=cross:RET/S34/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A31[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A31[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L30[0] path=cross:RET/S34/A31[0]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A31[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A31[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L30[1] path=cross:RET/S34/A31[1]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A31[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A31[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L30[2] path=cross:RET/S34/A31[2]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A31[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A31[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L30[3] path=cross:RET/S34/A31[3]/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A33[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A33[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L32[0] path=cross:RET/S34/A33[0]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A33[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A33[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L32[1] path=cross:RET/S34/A33[1]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A33[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A33[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L32[2] path=cross:RET/S34/A33[2]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A33[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A33[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L32[3] path=cross:RET/S34/A33[3]/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
