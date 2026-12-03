/* AUTO-GENERATED two-direction oracle worker for case r999001-013. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;
extern af_arg_P2_t af_obs_P2;
extern af_arg_P3_t af_obs_P3;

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
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S6 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S6_el };

static ffi_type *af_ffi_S10_el[] = {
    &ffi_type_float,
    &af_ffi_S6,
    &af_ffi_S6,
    &af_ffi_S6,
    &af_ffi_S6,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S10 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S10_el };

static ffi_type *af_ffi_S15_el[] = {
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S15 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S15_el };

static ffi_type *af_ffi_S20_el[] = {
    &af_ffi_S15,
    &ffi_type_sint8,
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S20 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S20_el };

static ffi_type *af_ffi_S31_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S31 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S31_el };

static ffi_type *af_ffi_S33_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &af_ffi_S31,
    &af_ffi_S31,
    NULL
};
static ffi_type af_ffi_S33 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S33_el };

static void af_emit_ffi_layout(void) {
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3) {
    af_R_t af_r;
    af_r = (uint64_t)(p_P3.f_A32[0].f_A30[3]);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x000000003e800000ULL; memcpy(&(*dst).f_L1, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A7[0].f_L2, &af_b, 8); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_A7[0].f_A4[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000bf000000ULL; memcpy(&(*dst).f_A7[0].f_A4[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A7[0].f_A4[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A7[0].f_L5, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A7[1].f_L2, &af_b, 8); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_A7[1].f_A4[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_A7[1].f_A4[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000044800000ULL; memcpy(&(*dst).f_A7[1].f_A4[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A7[1].f_L5, &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A7[2].f_L2, &af_b, 8); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_A7[2].f_A4[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000042800000ULL; memcpy(&(*dst).f_A7[2].f_A4[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000042800000ULL; memcpy(&(*dst).f_A7[2].f_A4[2], &af_b, 4); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_A7[2].f_L5, &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_A7[3].f_L2, &af_b, 8); }
    { uint64_t af_b = 0x00000000bf000000ULL; memcpy(&(*dst).f_A7[3].f_A4[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000041fd0000ULL; memcpy(&(*dst).f_A7[3].f_A4[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000042000000ULL; memcpy(&(*dst).f_A7[3].f_A4[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A7[3].f_L5, &af_b, 8); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A9[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A9[1], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A9[2], &af_b, 1); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S15.f_L11, &af_b, 4); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S15.f_A13[0], &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S15.f_A13[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S15.f_A13[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S15.f_A13[3], &af_b, 2); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_S15.f_L14, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L16, &af_b, 1); }
    { uint64_t af_b = 0x4040000000000000ULL; memcpy(&(*dst).f_L17, &af_b, 8); }
    { uint64_t af_b = 0x0000000044800000ULL; memcpy(&(*dst).f_L18, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L19, &af_b, 2); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_A22[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_A22[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_A32[0].f_A24[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A32[0].f_A24[1], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A32[0].f_A24[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A32[0].f_A24[3], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A32[0].f_A26[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A32[0].f_L27, &af_b, 4); }
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst).f_A32[0].f_L28, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A32[0].f_A30[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A32[0].f_A30[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_A32[0].f_A30[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_A32[0].f_A30[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A32[1].f_A24[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A32[1].f_A24[1], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A32[1].f_A24[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A32[1].f_A24[3], &af_b, 8); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A32[1].f_A26[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A32[1].f_L27, &af_b, 4); }
    { uint64_t af_b = 0xc008000000000000ULL; memcpy(&(*dst).f_A32[1].f_L28, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A32[1].f_A30[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A32[1].f_A30[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A32[1].f_A30[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A32[1].f_A30[3], &af_b, 1); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3);
}

static void af_closure_cb(ffi_cif *cif, void *out, void **args, void *ctx) {
    (void)cif; (void)ctx;
    af_arg_P0_t l_P0;
    af_arg_P1_t l_P1;
    af_arg_P2_t l_P2;
    af_arg_P3_t l_P3;
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    memcpy(&l_P2, args[2], sizeof(l_P2));
    memcpy(&l_P3, args[3], sizeof(l_P3));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r999001-013\n");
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
    af_rs_call.g0 = af_guard_magic("ret:call:g0"); af_rs_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &ffi_type_uint64;
    af_argtypes[1] = &af_ffi_S10;
    af_argtypes[2] = &af_ffi_S20;
    af_argtypes[3] = &af_ffi_S33;
    af_argtypes[4] = NULL;
    ffi_type *af_rtype = &ffi_type_uint64;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 4, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_vals[2] = &af_wc_P2.v;
    af_vals[3] = &af_wc_P3.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir, 8); memcpy(&af_w, &af_exp, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L34 path=RET/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    af_check_guard(af_wp_P0.g0, af_guard_magic("arg:P0:pristine:g0"), "direct", "arg:P0:pristine:g0", &n_direct);
    af_check_guard(af_wp_P0.g1, af_guard_magic("arg:P0:pristine:g1"), "direct", "arg:P0:pristine:g1", &n_direct);
    af_check_guard(af_wp_P1.g0, af_guard_magic("arg:P1:pristine:g0"), "direct", "arg:P1:pristine:g0", &n_direct);
    af_check_guard(af_wp_P1.g1, af_guard_magic("arg:P1:pristine:g1"), "direct", "arg:P1:pristine:g1", &n_direct);
    af_check_guard(af_wp_P2.g0, af_guard_magic("arg:P2:pristine:g0"), "direct", "arg:P2:pristine:g0", &n_direct);
    af_check_guard(af_wp_P2.g1, af_guard_magic("arg:P2:pristine:g1"), "direct", "arg:P2:pristine:g1", &n_direct);
    af_check_guard(af_wp_P3.g0, af_guard_magic("arg:P3:pristine:g0"), "direct", "arg:P3:pristine:g0", &n_direct);
    af_check_guard(af_wp_P3.g1, af_guard_magic("arg:P3:pristine:g1"), "direct", "arg:P3:pristine:g1", &n_direct);
    ffi_call(&af_cif, FFI_FN(af_native_fn), &af_rs_call.slot, af_vals);
    af_check_guard(af_wc_P0.g0, af_guard_magic("arg:P0:call:g0"), "call", "arg:P0:call:g0", &n_call);
    af_check_guard(af_wc_P0.g1, af_guard_magic("arg:P0:call:g1"), "call", "arg:P0:call:g1", &n_call);
    af_check_guard(af_wc_P1.g0, af_guard_magic("arg:P1:call:g0"), "call", "arg:P1:call:g0", &n_call);
    af_check_guard(af_wc_P1.g1, af_guard_magic("arg:P1:call:g1"), "call", "arg:P1:call:g1", &n_call);
    af_check_guard(af_wc_P2.g0, af_guard_magic("arg:P2:call:g0"), "call", "arg:P2:call:g0", &n_call);
    af_check_guard(af_wc_P2.g1, af_guard_magic("arg:P2:call:g1"), "call", "arg:P2:call:g1", &n_call);
    af_check_guard(af_wc_P3.g0, af_guard_magic("arg:P3:call:g0"), "call", "arg:P3:call:g0", &n_call);
    af_check_guard(af_wc_P3.g1, af_guard_magic("arg:P3:call:g1"), "call", "arg:P3:call:g1", &n_call);
    af_check_guard(af_rs_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rs_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wc_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 4); memcpy(&af_w, &af_wc_P1.v.f_L1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/S10/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_L2, 8); memcpy(&af_w, &af_wc_P1.v.f_A7[0].f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0] path=P1/S10/A7[0]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_A4[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[0].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][0] path=P1/S10/A7[0]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_A4[1], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[0].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][1] path=P1/S10/A7[0]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_A4[2], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[0].f_A4[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][2] path=P1/S10/A7[0]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_L5, 8); memcpy(&af_w, &af_wc_P1.v.f_A7[0].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P1/S10/A7[0]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_L2, 8); memcpy(&af_w, &af_wc_P1.v.f_A7[1].f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1] path=P1/S10/A7[1]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_A4[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[1].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][0] path=P1/S10/A7[1]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_A4[1], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[1].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][1] path=P1/S10/A7[1]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_A4[2], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[1].f_A4[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][2] path=P1/S10/A7[1]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_L5, 8); memcpy(&af_w, &af_wc_P1.v.f_A7[1].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=P1/S10/A7[1]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_L2, 8); memcpy(&af_w, &af_wc_P1.v.f_A7[2].f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[2] path=P1/S10/A7[2]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_A4[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[2].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][0] path=P1/S10/A7[2]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_A4[1], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[2].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][1] path=P1/S10/A7[2]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_A4[2], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[2].f_A4[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][2] path=P1/S10/A7[2]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_L5, 8); memcpy(&af_w, &af_wc_P1.v.f_A7[2].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2] path=P1/S10/A7[2]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_L2, 8); memcpy(&af_w, &af_wc_P1.v.f_A7[3].f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[3] path=P1/S10/A7[3]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_A4[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[3].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][0] path=P1/S10/A7[3]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_A4[1], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[3].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][1] path=P1/S10/A7[3]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_A4[2], 4); memcpy(&af_w, &af_wc_P1.v.f_A7[3].f_A4[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][2] path=P1/S10/A7[3]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_L5, 8); memcpy(&af_w, &af_wc_P1.v.f_A7[3].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[3] path=P1/S10/A7[3]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A9[0], 1); memcpy(&af_w, &af_wc_P1.v.f_A9[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0] path=P1/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A9[1], 1); memcpy(&af_w, &af_wc_P1.v.f_A9[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[1] path=P1/S10/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A9[2], 1); memcpy(&af_w, &af_wc_P1.v.f_A9[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[2] path=P1/S10/A9[2]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_L11, 4); memcpy(&af_w, &af_wc_P2.v.f_S15.f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P2/S20/S15/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_A13[0], 2); memcpy(&af_w, &af_wc_P2.v.f_S15.f_A13[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0] path=P2/S20/S15/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_A13[1], 2); memcpy(&af_w, &af_wc_P2.v.f_S15.f_A13[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1] path=P2/S20/S15/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_A13[2], 2); memcpy(&af_w, &af_wc_P2.v.f_S15.f_A13[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[2] path=P2/S20/S15/A13[2]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_A13[3], 2); memcpy(&af_w, &af_wc_P2.v.f_S15.f_A13[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[3] path=P2/S20/S15/A13[3]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_L14, 8); memcpy(&af_w, &af_wc_P2.v.f_S15.f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P2/S20/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L16, 1); memcpy(&af_w, &af_wc_P2.v.f_L16, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P2/S20/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L17, 8); memcpy(&af_w, &af_wc_P2.v.f_L17, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=P2/S20/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L18, 4); memcpy(&af_w, &af_wc_P2.v.f_L18, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=P2/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L19, 2); memcpy(&af_w, &af_wc_P2.v.f_L19, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=P2/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A22[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0] path=P3/S33/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A22[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1] path=P3/S33/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A24[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A24[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][0] path=P3/S33/A32[0]/S31/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A24[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A24[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][1] path=P3/S33/A32[0]/S31/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A24[2], 8); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A24[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][2] path=P3/S33/A32[0]/S31/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A24[3], 8); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A24[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][3] path=P3/S33/A32[0]/S31/A24[3]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A26[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A26[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[0][0] path=P3/S33/A32[0]/S31/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_L27, 4); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_L27, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0] path=P3/S33/A32[0]/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_L28, 8); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=P3/S33/A32[0]/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A30[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A30[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][0] path=P3/S33/A32[0]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A30[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A30[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][1] path=P3/S33/A32[0]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A30[2], 1); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A30[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][2] path=P3/S33/A32[0]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A30[3], 1); memcpy(&af_w, &af_wc_P3.v.f_A32[0].f_A30[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][3] path=P3/S33/A32[0]/S31/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A24[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A24[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][0] path=P3/S33/A32[1]/S31/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A24[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A24[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][1] path=P3/S33/A32[1]/S31/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A24[2], 8); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A24[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][2] path=P3/S33/A32[1]/S31/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A24[3], 8); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A24[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][3] path=P3/S33/A32[1]/S31/A24[3]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A26[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A26[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[1][0] path=P3/S33/A32[1]/S31/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_L27, 4); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_L27, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[1] path=P3/S33/A32[1]/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_L28, 8); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=P3/S33/A32[1]/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A30[0], 1); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A30[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][0] path=P3/S33/A32[1]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A30[1], 1); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A30[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][1] path=P3/S33/A32[1]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A30[2], 1); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A30[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][2] path=P3/S33/A32[1]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A30[3], 1); memcpy(&af_w, &af_wc_P3.v.f_A32[1].f_A30[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][3] path=P3/S33/A32[1]/S31/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L1, 4); memcpy(&af_w, &af_wp_P1.v.f_L1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/S10/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[0].f_L2, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0] path=preserve:P1/S10/A7[0]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[0].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][0] path=preserve:P1/S10/A7[0]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[0].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][1] path=preserve:P1/S10/A7[0]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[0].f_A4[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_A4[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][2] path=preserve:P1/S10/A7[0]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[0].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P1/S10/A7[0]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[1].f_L2, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[1] path=preserve:P1/S10/A7[1]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[1].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][0] path=preserve:P1/S10/A7[1]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[1].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][1] path=preserve:P1/S10/A7[1]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[1].f_A4[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_A4[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[1][2] path=preserve:P1/S10/A7[1]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[1].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=preserve:P1/S10/A7[1]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[2].f_L2, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[2] path=preserve:P1/S10/A7[2]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[2].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][0] path=preserve:P1/S10/A7[2]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[2].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][1] path=preserve:P1/S10/A7[2]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[2].f_A4[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_A4[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[2][2] path=preserve:P1/S10/A7[2]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[2].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2] path=preserve:P1/S10/A7[2]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[3].f_L2, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_L2, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[3] path=preserve:P1/S10/A7[3]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[3].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][0] path=preserve:P1/S10/A7[3]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[3].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][1] path=preserve:P1/S10/A7[3]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[3].f_A4[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_A4[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[3][2] path=preserve:P1/S10/A7[3]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A7[3].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[3] path=preserve:P1/S10/A7[3]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A9[0], 1); memcpy(&af_w, &af_wp_P1.v.f_A9[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0] path=preserve:P1/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A9[1], 1); memcpy(&af_w, &af_wp_P1.v.f_A9[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[1] path=preserve:P1/S10/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A9[2], 1); memcpy(&af_w, &af_wp_P1.v.f_A9[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[2] path=preserve:P1/S10/A9[2]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S15.f_L11, 4); memcpy(&af_w, &af_wp_P2.v.f_S15.f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P2/S20/S15/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S15.f_A13[0], 2); memcpy(&af_w, &af_wp_P2.v.f_S15.f_A13[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[0] path=preserve:P2/S20/S15/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S15.f_A13[1], 2); memcpy(&af_w, &af_wp_P2.v.f_S15.f_A13[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[1] path=preserve:P2/S20/S15/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S15.f_A13[2], 2); memcpy(&af_w, &af_wp_P2.v.f_S15.f_A13[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[2] path=preserve:P2/S20/S15/A13[2]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S15.f_A13[3], 2); memcpy(&af_w, &af_wp_P2.v.f_S15.f_A13[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12[3] path=preserve:P2/S20/S15/A13[3]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S15.f_L14, 8); memcpy(&af_w, &af_wp_P2.v.f_S15.f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P2/S20/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L16, 1); memcpy(&af_w, &af_wp_P2.v.f_L16, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P2/S20/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L17, 8); memcpy(&af_w, &af_wp_P2.v.f_L17, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L17 path=preserve:P2/S20/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L18, 4); memcpy(&af_w, &af_wp_P2.v.f_L18, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=preserve:P2/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L19, 2); memcpy(&af_w, &af_wp_P2.v.f_L19, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=preserve:P2/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A22[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0] path=preserve:P3/S33/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A22[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A22[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1] path=preserve:P3/S33/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A24[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A24[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][0] path=preserve:P3/S33/A32[0]/S31/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A24[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A24[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][1] path=preserve:P3/S33/A32[0]/S31/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A24[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A24[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][2] path=preserve:P3/S33/A32[0]/S31/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A24[3], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A24[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][3] path=preserve:P3/S33/A32[0]/S31/A24[3]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A26[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A26[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[0][0] path=preserve:P3/S33/A32[0]/S31/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_L27, 4); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_L27, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0] path=preserve:P3/S33/A32[0]/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_L28, 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=preserve:P3/S33/A32[0]/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A30[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A30[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][0] path=preserve:P3/S33/A32[0]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A30[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A30[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][1] path=preserve:P3/S33/A32[0]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A30[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A30[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][2] path=preserve:P3/S33/A32[0]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[0].f_A30[3], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A30[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0][3] path=preserve:P3/S33/A32[0]/S31/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A24[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A24[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][0] path=preserve:P3/S33/A32[1]/S31/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A24[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A24[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][1] path=preserve:P3/S33/A32[1]/S31/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A24[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A24[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][2] path=preserve:P3/S33/A32[1]/S31/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A24[3], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A24[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][3] path=preserve:P3/S33/A32[1]/S31/A24[3]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A26[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A26[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[1][0] path=preserve:P3/S33/A32[1]/S31/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_L27, 4); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_L27, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[1] path=preserve:P3/S33/A32[1]/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_L28, 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=preserve:P3/S33/A32[1]/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A30[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A30[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][0] path=preserve:P3/S33/A32[1]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A30[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A30[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][1] path=preserve:P3/S33/A32[1]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A30[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A30[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][2] path=preserve:P3/S33/A32[1]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A32[1].f_A30[3], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A30[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[1][3] path=preserve:P3/S33/A32[1]/S31/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 8); memcpy(&af_w, &af_exp, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L34 path=RET/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v);

    af_check_guard(af_wl_P0.g0, af_guard_magic("arg:P0:closure:g0"), "closure", "arg:P0:closure:g0", &n_clo);
    af_check_guard(af_wl_P0.g1, af_guard_magic("arg:P0:closure:g1"), "closure", "arg:P0:closure:g1", &n_clo);
    af_check_guard(af_wl_P1.g0, af_guard_magic("arg:P1:closure:g0"), "closure", "arg:P1:closure:g0", &n_clo);
    af_check_guard(af_wl_P1.g1, af_guard_magic("arg:P1:closure:g1"), "closure", "arg:P1:closure:g1", &n_clo);
    af_check_guard(af_wl_P2.g0, af_guard_magic("arg:P2:closure:g0"), "closure", "arg:P2:closure:g0", &n_clo);
    af_check_guard(af_wl_P2.g1, af_guard_magic("arg:P2:closure:g1"), "closure", "arg:P2:closure:g1", &n_clo);
    af_check_guard(af_wl_P3.g0, af_guard_magic("arg:P3:closure:g0"), "closure", "arg:P3:closure:g0", &n_clo);
    af_check_guard(af_wl_P3.g1, af_guard_magic("arg:P3:closure:g1"), "closure", "arg:P3:closure:g1", &n_clo);
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wl_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L1, 4); memcpy(&af_w, &af_wl_P1.v.f_L1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/S10/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_L2, 8); memcpy(&af_w, &af_wl_P1.v.f_A7[0].f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0] path=P1/S10/A7[0]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_A4[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[0].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][0] path=P1/S10/A7[0]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_A4[1], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[0].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][1] path=P1/S10/A7[0]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_A4[2], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[0].f_A4[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][2] path=P1/S10/A7[0]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[0].f_L5, 8); memcpy(&af_w, &af_wl_P1.v.f_A7[0].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P1/S10/A7[0]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_L2, 8); memcpy(&af_w, &af_wl_P1.v.f_A7[1].f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1] path=P1/S10/A7[1]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_A4[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[1].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][0] path=P1/S10/A7[1]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_A4[1], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[1].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][1] path=P1/S10/A7[1]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_A4[2], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[1].f_A4[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][2] path=P1/S10/A7[1]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[1].f_L5, 8); memcpy(&af_w, &af_wl_P1.v.f_A7[1].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=P1/S10/A7[1]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_L2, 8); memcpy(&af_w, &af_wl_P1.v.f_A7[2].f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[2] path=P1/S10/A7[2]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_A4[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[2].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][0] path=P1/S10/A7[2]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_A4[1], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[2].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][1] path=P1/S10/A7[2]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_A4[2], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[2].f_A4[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][2] path=P1/S10/A7[2]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[2].f_L5, 8); memcpy(&af_w, &af_wl_P1.v.f_A7[2].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2] path=P1/S10/A7[2]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_L2, 8); memcpy(&af_w, &af_wl_P1.v.f_A7[3].f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[3] path=P1/S10/A7[3]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_A4[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[3].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][0] path=P1/S10/A7[3]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_A4[1], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[3].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][1] path=P1/S10/A7[3]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_A4[2], 4); memcpy(&af_w, &af_wl_P1.v.f_A7[3].f_A4[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][2] path=P1/S10/A7[3]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A7[3].f_L5, 8); memcpy(&af_w, &af_wl_P1.v.f_A7[3].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[3] path=P1/S10/A7[3]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A9[0], 1); memcpy(&af_w, &af_wl_P1.v.f_A9[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0] path=P1/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A9[1], 1); memcpy(&af_w, &af_wl_P1.v.f_A9[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[1] path=P1/S10/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A9[2], 1); memcpy(&af_w, &af_wl_P1.v.f_A9[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[2] path=P1/S10/A9[2]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_L11, 4); memcpy(&af_w, &af_wl_P2.v.f_S15.f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P2/S20/S15/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_A13[0], 2); memcpy(&af_w, &af_wl_P2.v.f_S15.f_A13[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0] path=P2/S20/S15/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_A13[1], 2); memcpy(&af_w, &af_wl_P2.v.f_S15.f_A13[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1] path=P2/S20/S15/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_A13[2], 2); memcpy(&af_w, &af_wl_P2.v.f_S15.f_A13[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[2] path=P2/S20/S15/A13[2]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_A13[3], 2); memcpy(&af_w, &af_wl_P2.v.f_S15.f_A13[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[3] path=P2/S20/S15/A13[3]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S15.f_L14, 8); memcpy(&af_w, &af_wl_P2.v.f_S15.f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P2/S20/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L16, 1); memcpy(&af_w, &af_wl_P2.v.f_L16, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P2/S20/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L17, 8); memcpy(&af_w, &af_wl_P2.v.f_L17, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=P2/S20/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L18, 4); memcpy(&af_w, &af_wl_P2.v.f_L18, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=P2/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L19, 2); memcpy(&af_w, &af_wl_P2.v.f_L19, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=P2/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A22[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0] path=P3/S33/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A22[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A22[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1] path=P3/S33/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A24[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A24[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][0] path=P3/S33/A32[0]/S31/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A24[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A24[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][1] path=P3/S33/A32[0]/S31/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A24[2], 8); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A24[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][2] path=P3/S33/A32[0]/S31/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A24[3], 8); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A24[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][3] path=P3/S33/A32[0]/S31/A24[3]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A26[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A26[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[0][0] path=P3/S33/A32[0]/S31/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_L27, 4); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_L27, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0] path=P3/S33/A32[0]/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_L28, 8); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=P3/S33/A32[0]/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A30[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A30[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][0] path=P3/S33/A32[0]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A30[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A30[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][1] path=P3/S33/A32[0]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A30[2], 1); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A30[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][2] path=P3/S33/A32[0]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[0].f_A30[3], 1); memcpy(&af_w, &af_wl_P3.v.f_A32[0].f_A30[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][3] path=P3/S33/A32[0]/S31/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A24[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A24[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][0] path=P3/S33/A32[1]/S31/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A24[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A24[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][1] path=P3/S33/A32[1]/S31/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A24[2], 8); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A24[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][2] path=P3/S33/A32[1]/S31/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A24[3], 8); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A24[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][3] path=P3/S33/A32[1]/S31/A24[3]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A26[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A26[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[1][0] path=P3/S33/A32[1]/S31/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_L27, 4); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_L27, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[1] path=P3/S33/A32[1]/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_L28, 8); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=P3/S33/A32[1]/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A30[0], 1); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A30[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][0] path=P3/S33/A32[1]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A30[1], 1); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A30[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][1] path=P3/S33/A32[1]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A30[2], 1); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A30[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][2] path=P3/S33/A32[1]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A32[1].f_A30[3], 1); memcpy(&af_w, &af_wl_P3.v.f_A32[1].f_A30[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][3] path=P3/S33/A32[1]/S31/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L1, 4); memcpy(&af_w, &af_wp_P1.v.f_L1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/S10/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[0].f_L2, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0] path=preserve-closure:P1/S10/A7[0]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[0].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][0] path=preserve-closure:P1/S10/A7[0]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[0].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][1] path=preserve-closure:P1/S10/A7[0]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[0].f_A4[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_A4[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][2] path=preserve-closure:P1/S10/A7[0]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[0].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[0].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P1/S10/A7[0]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[1].f_L2, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[1] path=preserve-closure:P1/S10/A7[1]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[1].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][0] path=preserve-closure:P1/S10/A7[1]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[1].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][1] path=preserve-closure:P1/S10/A7[1]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[1].f_A4[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_A4[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[1][2] path=preserve-closure:P1/S10/A7[1]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[1].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[1].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=preserve-closure:P1/S10/A7[1]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[2].f_L2, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[2] path=preserve-closure:P1/S10/A7[2]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[2].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][0] path=preserve-closure:P1/S10/A7[2]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[2].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][1] path=preserve-closure:P1/S10/A7[2]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[2].f_A4[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_A4[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[2][2] path=preserve-closure:P1/S10/A7[2]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[2].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[2].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2] path=preserve-closure:P1/S10/A7[2]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[3].f_L2, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_L2, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[3] path=preserve-closure:P1/S10/A7[3]/S6/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[3].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][0] path=preserve-closure:P1/S10/A7[3]/S6/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[3].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][1] path=preserve-closure:P1/S10/A7[3]/S6/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[3].f_A4[2], 4); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_A4[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[3][2] path=preserve-closure:P1/S10/A7[3]/S6/A4[2]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A7[3].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A7[3].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[3] path=preserve-closure:P1/S10/A7[3]/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A9[0], 1); memcpy(&af_w, &af_wp_P1.v.f_A9[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0] path=preserve-closure:P1/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A9[1], 1); memcpy(&af_w, &af_wp_P1.v.f_A9[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[1] path=preserve-closure:P1/S10/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A9[2], 1); memcpy(&af_w, &af_wp_P1.v.f_A9[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[2] path=preserve-closure:P1/S10/A9[2]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S15.f_L11, 4); memcpy(&af_w, &af_wp_P2.v.f_S15.f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P2/S20/S15/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S15.f_A13[0], 2); memcpy(&af_w, &af_wp_P2.v.f_S15.f_A13[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[0] path=preserve-closure:P2/S20/S15/A13[0]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S15.f_A13[1], 2); memcpy(&af_w, &af_wp_P2.v.f_S15.f_A13[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[1] path=preserve-closure:P2/S20/S15/A13[1]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S15.f_A13[2], 2); memcpy(&af_w, &af_wp_P2.v.f_S15.f_A13[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[2] path=preserve-closure:P2/S20/S15/A13[2]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S15.f_A13[3], 2); memcpy(&af_w, &af_wp_P2.v.f_S15.f_A13[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12[3] path=preserve-closure:P2/S20/S15/A13[3]/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S15.f_L14, 8); memcpy(&af_w, &af_wp_P2.v.f_S15.f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P2/S20/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L16, 1); memcpy(&af_w, &af_wp_P2.v.f_L16, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P2/S20/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L17, 8); memcpy(&af_w, &af_wp_P2.v.f_L17, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L17 path=preserve-closure:P2/S20/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L18, 4); memcpy(&af_w, &af_wp_P2.v.f_L18, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=preserve-closure:P2/S20/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L19, 2); memcpy(&af_w, &af_wp_P2.v.f_L19, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=preserve-closure:P2/S20/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A22[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0] path=preserve-closure:P3/S33/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A22[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A22[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1] path=preserve-closure:P3/S33/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A24[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A24[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][0] path=preserve-closure:P3/S33/A32[0]/S31/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A24[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A24[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][1] path=preserve-closure:P3/S33/A32[0]/S31/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A24[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A24[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][2] path=preserve-closure:P3/S33/A32[0]/S31/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A24[3], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A24[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][3] path=preserve-closure:P3/S33/A32[0]/S31/A24[3]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A26[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A26[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[0][0] path=preserve-closure:P3/S33/A32[0]/S31/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_L27, 4); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_L27, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0] path=preserve-closure:P3/S33/A32[0]/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_L28, 8); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=preserve-closure:P3/S33/A32[0]/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A30[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A30[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][0] path=preserve-closure:P3/S33/A32[0]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A30[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A30[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][1] path=preserve-closure:P3/S33/A32[0]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A30[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A30[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][2] path=preserve-closure:P3/S33/A32[0]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[0].f_A30[3], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[0].f_A30[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0][3] path=preserve-closure:P3/S33/A32[0]/S31/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A24[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A24[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][0] path=preserve-closure:P3/S33/A32[1]/S31/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A24[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A24[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][1] path=preserve-closure:P3/S33/A32[1]/S31/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A24[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A24[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][2] path=preserve-closure:P3/S33/A32[1]/S31/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A24[3], 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A24[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][3] path=preserve-closure:P3/S33/A32[1]/S31/A24[3]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A26[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A26[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[1][0] path=preserve-closure:P3/S33/A32[1]/S31/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_L27, 4); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_L27, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[1] path=preserve-closure:P3/S33/A32[1]/S31/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_L28, 8); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=preserve-closure:P3/S33/A32[1]/S31/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A30[0], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A30[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][0] path=preserve-closure:P3/S33/A32[1]/S31/A30[0]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A30[1], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A30[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][1] path=preserve-closure:P3/S33/A32[1]/S31/A30[1]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A30[2], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A30[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][2] path=preserve-closure:P3/S33/A32[1]/S31/A30[2]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A32[1].f_A30[3], 1); memcpy(&af_w, &af_wp_P3.v.f_A32[1].f_A30[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[1][3] path=preserve-closure:P3/S33/A32[1]/S31/A30[3]/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v, 8); memcpy(&af_w, &af_exp, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L34 path=RET/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 8); memcpy(&af_w, &af_rc_cl.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L34 path=cross:RET/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
