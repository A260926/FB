/* AUTO-GENERATED two-direction oracle worker for case r2026-011. */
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

static ffi_type *af_ffi_S9_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S9 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S9_el };

static ffi_type *af_ffi_S15_el[] = {
    &af_ffi_S9,
    &ffi_type_float,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S15 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S15_el };

static ffi_type *af_ffi_S17_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S17 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S17_el };

static ffi_type *af_ffi_S23_el[] = {
    &af_ffi_S17,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S23 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S23_el };

static ffi_type *af_ffi_S30_el[] = {
    &af_ffi_S23,
    &ffi_type_float,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S30 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S30_el };

static ffi_type *af_ffi_S33_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S33 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S33_el };

static ffi_type *af_ffi_S37_el[] = {
    &ffi_type_float,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S37 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S37_el };

static ffi_type *af_ffi_S42_el[] = {
    &ffi_type_sint32,
    &af_ffi_S37,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S42 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S42_el };

static void af_emit_ffi_layout(void) {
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S9, af_off);
        printf("FL S9 %zu %u\n", (size_t)af_ffi_S9.size, (unsigned)af_ffi_S9.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S9.elements[af_i] != NULL) {
                printf("FO S9 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S9 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3) {
    af_R_t af_r;
    af_r.f_L34 = (int32_t)((p_P1.f_A10[0].f_A4[0]) + (p_P2.f_S23.f_A19[3]));
    af_r.f_S37.f_L35 = (float)(p_P2.f_A29[3]);
    af_r.f_S37.f_L36 = (int32_t)(p_P3.f_L32);
    af_r.f_L38 = (uint16_t)((p_P2.f_L25) + (3));
    af_r.f_A40[0] = (uint16_t)((p_P1.f_A10[0].f_A4[1]) + (3));
    af_r.f_A40[1] = (uint16_t)((p_P2.f_A29[0]) + (p_P3.f_L31));
    af_r.f_A40[2] = (uint16_t)((p_P2.f_S23.f_A19[1]) + (2));
    af_r.f_L41 = (float)(p_P3.f_L32);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A10[0].f_A2[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A10[0].f_A2[1], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_A10[0].f_A2[2], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A10[0].f_A2[3], &af_b, 8); }
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_A10[0].f_A4[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_A10[0].f_A4[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A10[0].f_L5, &af_b, 8); }
    { uint64_t af_b = 0x0000000041420000ULL; memcpy(&(*dst).f_A10[0].f_L6, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A10[0].f_A8[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_L11, &af_b, 4); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L12, &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_A14[0], &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S23.f_S17.f_L16, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S23.f_A19[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S23.f_A19[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S23.f_A19[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S23.f_A19[3], &af_b, 1); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S23.f_L20, &af_b, 2); }
    { uint64_t af_b = 0x000000003e800000ULL; memcpy(&(*dst).f_S23.f_A22[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_S23.f_A22[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000043800000ULL; memcpy(&(*dst).f_S23.f_A22[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000044800000ULL; memcpy(&(*dst).f_L24, &af_b, 4); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_L25, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A27[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_A29[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A29[1], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A29[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A29[3], &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_L31, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_L32, &af_b, 1); }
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
    printf("AFCASE r2026-011\n");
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
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &ffi_type_double;
    af_argtypes[1] = &af_ffi_S15;
    af_argtypes[2] = &af_ffi_S30;
    af_argtypes[3] = &af_ffi_S33;
    af_argtypes[4] = NULL;
    ffi_type *af_rtype = &af_ffi_S42;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L34, 4); memcpy(&af_w, &af_exp.f_L34, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L34 path=RET/S42/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_S37.f_L35, 4); memcpy(&af_w, &af_exp.f_S37.f_L35, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L35 path=RET/S42/S37/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_S37.f_L36, 4); memcpy(&af_w, &af_exp.f_S37.f_L36, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L36 path=RET/S42/S37/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L38, 2); memcpy(&af_w, &af_exp.f_L38, 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L38 path=RET/S42/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A40[0], 2); memcpy(&af_w, &af_exp.f_A40[0], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L39[0] path=RET/S42/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A40[1], 2); memcpy(&af_w, &af_exp.f_A40[1], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L39[1] path=RET/S42/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A40[2], 2); memcpy(&af_w, &af_exp.f_A40[2], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L39[2] path=RET/S42/A40[2]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L41, 4); memcpy(&af_w, &af_exp.f_L41, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L41 path=RET/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    af_check_guard(af_wp_P0.g0, af_guard_magic("arg:P0:pristine:g0"), "direct", "arg:P0:pristine:g0", &n_direct);
    af_check_guard(af_wp_P0.g1, af_guard_magic("arg:P0:pristine:g1"), "direct", "arg:P0:pristine:g1", &n_direct);
    af_check_guard(af_wp_P1.g0, af_guard_magic("arg:P1:pristine:g0"), "direct", "arg:P1:pristine:g0", &n_direct);
    af_check_guard(af_wp_P1.g1, af_guard_magic("arg:P1:pristine:g1"), "direct", "arg:P1:pristine:g1", &n_direct);
    af_check_guard(af_wp_P2.g0, af_guard_magic("arg:P2:pristine:g0"), "direct", "arg:P2:pristine:g0", &n_direct);
    af_check_guard(af_wp_P2.g1, af_guard_magic("arg:P2:pristine:g1"), "direct", "arg:P2:pristine:g1", &n_direct);
    af_check_guard(af_wp_P3.g0, af_guard_magic("arg:P3:pristine:g0"), "direct", "arg:P3:pristine:g0", &n_direct);
    af_check_guard(af_wp_P3.g1, af_guard_magic("arg:P3:pristine:g1"), "direct", "arg:P3:pristine:g1", &n_direct);
    ffi_call(&af_cif, FFI_FN(af_native_fn), &af_rc_call.v, af_vals);
    af_check_guard(af_wc_P0.g0, af_guard_magic("arg:P0:call:g0"), "call", "arg:P0:call:g0", &n_call);
    af_check_guard(af_wc_P0.g1, af_guard_magic("arg:P0:call:g1"), "call", "arg:P0:call:g1", &n_call);
    af_check_guard(af_wc_P1.g0, af_guard_magic("arg:P1:call:g0"), "call", "arg:P1:call:g0", &n_call);
    af_check_guard(af_wc_P1.g1, af_guard_magic("arg:P1:call:g1"), "call", "arg:P1:call:g1", &n_call);
    af_check_guard(af_wc_P2.g0, af_guard_magic("arg:P2:call:g0"), "call", "arg:P2:call:g0", &n_call);
    af_check_guard(af_wc_P2.g1, af_guard_magic("arg:P2:call:g1"), "call", "arg:P2:call:g1", &n_call);
    af_check_guard(af_wc_P3.g0, af_guard_magic("arg:P3:call:g0"), "call", "arg:P3:call:g0", &n_call);
    af_check_guard(af_wc_P3.g1, af_guard_magic("arg:P3:call:g1"), "call", "arg:P3:call:g1", &n_call);
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wc_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A2[0], 8); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_A2[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][0] path=P1/S15/A10[0]/S9/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A2[1], 8); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_A2[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][1] path=P1/S15/A10[0]/S9/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A2[2], 8); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_A2[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][2] path=P1/S15/A10[0]/S9/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A2[3], 8); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_A2[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][3] path=P1/S15/A10[0]/S9/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A4[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][0] path=P1/S15/A10[0]/S9/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A4[1], 4); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][1] path=P1/S15/A10[0]/S9/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_L5, 8); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P1/S15/A10[0]/S9/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_L6, 4); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_L6, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=P1/S15/A10[0]/S9/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A8[0], 1); memcpy(&af_w, &af_wc_P1.v.f_A10[0].f_A8[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[0][0] path=P1/S15/A10[0]/S9/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L11, 4); memcpy(&af_w, &af_wc_P1.v.f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P1/S15/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L12, 8); memcpy(&af_w, &af_wc_P1.v.f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=P1/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A14[0], 8); memcpy(&af_w, &af_wc_P1.v.f_A14[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=P1/S15/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_S17.f_L16, 4); memcpy(&af_w, &af_wc_P2.v.f_S23.f_S17.f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P2/S30/S23/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A19[0], 1); memcpy(&af_w, &af_wc_P2.v.f_S23.f_A19[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=P2/S30/S23/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A19[1], 1); memcpy(&af_w, &af_wc_P2.v.f_S23.f_A19[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[1] path=P2/S30/S23/A19[1]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A19[2], 1); memcpy(&af_w, &af_wc_P2.v.f_S23.f_A19[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[2] path=P2/S30/S23/A19[2]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A19[3], 1); memcpy(&af_w, &af_wc_P2.v.f_S23.f_A19[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[3] path=P2/S30/S23/A19[3]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_L20, 2); memcpy(&af_w, &af_wc_P2.v.f_S23.f_L20, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=P2/S30/S23/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A22[0], 4); memcpy(&af_w, &af_wc_P2.v.f_S23.f_A22[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0] path=P2/S30/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A22[1], 4); memcpy(&af_w, &af_wc_P2.v.f_S23.f_A22[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1] path=P2/S30/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A22[2], 4); memcpy(&af_w, &af_wc_P2.v.f_S23.f_A22[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[2] path=P2/S30/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L24, 4); memcpy(&af_w, &af_wc_P2.v.f_L24, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=P2/S30/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L25, 8); memcpy(&af_w, &af_wc_P2.v.f_L25, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=P2/S30/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A27[0], 1); memcpy(&af_w, &af_wc_P2.v.f_A27[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=P2/S30/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A29[0], 8); memcpy(&af_w, &af_wc_P2.v.f_A29[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=P2/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A29[1], 8); memcpy(&af_w, &af_wc_P2.v.f_A29[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=P2/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A29[2], 8); memcpy(&af_w, &af_wc_P2.v.f_A29[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=P2/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A29[3], 8); memcpy(&af_w, &af_wc_P2.v.f_A29[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[3] path=P2/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L31, 4); memcpy(&af_w, &af_wc_P3.v.f_L31, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=P3/S33/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L32, 1); memcpy(&af_w, &af_wc_P3.v.f_L32, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P3/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_A2[0], 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A2[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][0] path=preserve:P1/S15/A10[0]/S9/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_A2[1], 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A2[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][1] path=preserve:P1/S15/A10[0]/S9/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_A2[2], 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A2[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][2] path=preserve:P1/S15/A10[0]/S9/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_A2[3], 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A2[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0][3] path=preserve:P1/S15/A10[0]/S9/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A4[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][0] path=preserve:P1/S15/A10[0]/S9/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A4[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0][1] path=preserve:P1/S15/A10[0]/S9/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_L5, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P1/S15/A10[0]/S9/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_L6, 4); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_L6, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=preserve:P1/S15/A10[0]/S9/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A10[0].f_A8[0], 1); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A8[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7[0][0] path=preserve:P1/S15/A10[0]/S9/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L11, 4); memcpy(&af_w, &af_wp_P1.v.f_L11, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P1/S15/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L12, 8); memcpy(&af_w, &af_wp_P1.v.f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=preserve:P1/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A14[0], 8); memcpy(&af_w, &af_wp_P1.v.f_A14[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=preserve:P1/S15/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_S17.f_L16, 4); memcpy(&af_w, &af_wp_P2.v.f_S23.f_S17.f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P2/S30/S23/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_A19[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A19[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=preserve:P2/S30/S23/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_A19[1], 1); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A19[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[1] path=preserve:P2/S30/S23/A19[1]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_A19[2], 1); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A19[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[2] path=preserve:P2/S30/S23/A19[2]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_A19[3], 1); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A19[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[3] path=preserve:P2/S30/S23/A19[3]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_L20, 2); memcpy(&af_w, &af_wp_P2.v.f_S23.f_L20, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=preserve:P2/S30/S23/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_A22[0], 4); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A22[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0] path=preserve:P2/S30/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_A22[1], 4); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A22[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[1] path=preserve:P2/S30/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S23.f_A22[2], 4); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A22[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[2] path=preserve:P2/S30/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L24, 4); memcpy(&af_w, &af_wp_P2.v.f_L24, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24 path=preserve:P2/S30/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L25, 8); memcpy(&af_w, &af_wp_P2.v.f_L25, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25 path=preserve:P2/S30/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A27[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A27[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=preserve:P2/S30/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A29[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A29[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[0] path=preserve:P2/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A29[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A29[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[1] path=preserve:P2/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A29[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A29[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[2] path=preserve:P2/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A29[3], 8); memcpy(&af_w, &af_wp_P2.v.f_A29[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28[3] path=preserve:P2/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L31, 4); memcpy(&af_w, &af_wp_P3.v.f_L31, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=preserve:P3/S33/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L32, 1); memcpy(&af_w, &af_wp_P3.v.f_L32, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P3/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L34, 4); memcpy(&af_w, &af_exp.f_L34, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L34 path=RET/S42/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S37.f_L35, 4); memcpy(&af_w, &af_exp.f_S37.f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L35 path=RET/S42/S37/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S37.f_L36, 4); memcpy(&af_w, &af_exp.f_S37.f_L36, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L36 path=RET/S42/S37/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L38, 2); memcpy(&af_w, &af_exp.f_L38, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L38 path=RET/S42/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[0], 2); memcpy(&af_w, &af_exp.f_A40[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L39[0] path=RET/S42/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[1], 2); memcpy(&af_w, &af_exp.f_A40[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L39[1] path=RET/S42/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[2], 2); memcpy(&af_w, &af_exp.f_A40[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L39[2] path=RET/S42/A40[2]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L41, 4); memcpy(&af_w, &af_exp.f_L41, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L41 path=RET/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A2[0], 8); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_A2[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][0] path=P1/S15/A10[0]/S9/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A2[1], 8); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_A2[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][1] path=P1/S15/A10[0]/S9/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A2[2], 8); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_A2[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][2] path=P1/S15/A10[0]/S9/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A2[3], 8); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_A2[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][3] path=P1/S15/A10[0]/S9/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A4[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][0] path=P1/S15/A10[0]/S9/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A4[1], 4); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][1] path=P1/S15/A10[0]/S9/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_L5, 8); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P1/S15/A10[0]/S9/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_L6, 4); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_L6, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=P1/S15/A10[0]/S9/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A10[0].f_A8[0], 1); memcpy(&af_w, &af_wl_P1.v.f_A10[0].f_A8[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[0][0] path=P1/S15/A10[0]/S9/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L11, 4); memcpy(&af_w, &af_wl_P1.v.f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P1/S15/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L12, 8); memcpy(&af_w, &af_wl_P1.v.f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=P1/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A14[0], 8); memcpy(&af_w, &af_wl_P1.v.f_A14[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=P1/S15/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_S17.f_L16, 4); memcpy(&af_w, &af_wl_P2.v.f_S23.f_S17.f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P2/S30/S23/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A19[0], 1); memcpy(&af_w, &af_wl_P2.v.f_S23.f_A19[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=P2/S30/S23/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A19[1], 1); memcpy(&af_w, &af_wl_P2.v.f_S23.f_A19[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[1] path=P2/S30/S23/A19[1]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A19[2], 1); memcpy(&af_w, &af_wl_P2.v.f_S23.f_A19[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[2] path=P2/S30/S23/A19[2]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A19[3], 1); memcpy(&af_w, &af_wl_P2.v.f_S23.f_A19[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[3] path=P2/S30/S23/A19[3]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_L20, 2); memcpy(&af_w, &af_wl_P2.v.f_S23.f_L20, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=P2/S30/S23/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A22[0], 4); memcpy(&af_w, &af_wl_P2.v.f_S23.f_A22[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0] path=P2/S30/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A22[1], 4); memcpy(&af_w, &af_wl_P2.v.f_S23.f_A22[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1] path=P2/S30/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S23.f_A22[2], 4); memcpy(&af_w, &af_wl_P2.v.f_S23.f_A22[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[2] path=P2/S30/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L24, 4); memcpy(&af_w, &af_wl_P2.v.f_L24, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=P2/S30/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L25, 8); memcpy(&af_w, &af_wl_P2.v.f_L25, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=P2/S30/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A27[0], 1); memcpy(&af_w, &af_wl_P2.v.f_A27[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=P2/S30/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A29[0], 8); memcpy(&af_w, &af_wl_P2.v.f_A29[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=P2/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A29[1], 8); memcpy(&af_w, &af_wl_P2.v.f_A29[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=P2/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A29[2], 8); memcpy(&af_w, &af_wl_P2.v.f_A29[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=P2/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A29[3], 8); memcpy(&af_w, &af_wl_P2.v.f_A29[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[3] path=P2/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L31, 4); memcpy(&af_w, &af_wl_P3.v.f_L31, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=P3/S33/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L32, 1); memcpy(&af_w, &af_wl_P3.v.f_L32, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P3/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_A2[0], 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A2[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][0] path=preserve-closure:P1/S15/A10[0]/S9/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_A2[1], 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A2[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][1] path=preserve-closure:P1/S15/A10[0]/S9/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_A2[2], 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A2[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][2] path=preserve-closure:P1/S15/A10[0]/S9/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_A2[3], 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A2[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0][3] path=preserve-closure:P1/S15/A10[0]/S9/A2[3]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_A4[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A4[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][0] path=preserve-closure:P1/S15/A10[0]/S9/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_A4[1], 4); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A4[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0][1] path=preserve-closure:P1/S15/A10[0]/S9/A4[1]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_L5, 8); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_L5, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P1/S15/A10[0]/S9/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_L6, 4); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_L6, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=preserve-closure:P1/S15/A10[0]/S9/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A10[0].f_A8[0], 1); memcpy(&af_w, &af_wp_P1.v.f_A10[0].f_A8[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7[0][0] path=preserve-closure:P1/S15/A10[0]/S9/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L11, 4); memcpy(&af_w, &af_wp_P1.v.f_L11, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P1/S15/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L12, 8); memcpy(&af_w, &af_wp_P1.v.f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=preserve-closure:P1/S15/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A14[0], 8); memcpy(&af_w, &af_wp_P1.v.f_A14[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=preserve-closure:P1/S15/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_S17.f_L16, 4); memcpy(&af_w, &af_wp_P2.v.f_S23.f_S17.f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P2/S30/S23/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_A19[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A19[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=preserve-closure:P2/S30/S23/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_A19[1], 1); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A19[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[1] path=preserve-closure:P2/S30/S23/A19[1]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_A19[2], 1); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A19[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[2] path=preserve-closure:P2/S30/S23/A19[2]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_A19[3], 1); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A19[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[3] path=preserve-closure:P2/S30/S23/A19[3]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_L20, 2); memcpy(&af_w, &af_wp_P2.v.f_S23.f_L20, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=preserve-closure:P2/S30/S23/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_A22[0], 4); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A22[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0] path=preserve-closure:P2/S30/S23/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_A22[1], 4); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A22[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[1] path=preserve-closure:P2/S30/S23/A22[1]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S23.f_A22[2], 4); memcpy(&af_w, &af_wp_P2.v.f_S23.f_A22[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[2] path=preserve-closure:P2/S30/S23/A22[2]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L24, 4); memcpy(&af_w, &af_wp_P2.v.f_L24, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24 path=preserve-closure:P2/S30/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L25, 8); memcpy(&af_w, &af_wp_P2.v.f_L25, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25 path=preserve-closure:P2/S30/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A27[0], 1); memcpy(&af_w, &af_wp_P2.v.f_A27[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=preserve-closure:P2/S30/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A29[0], 8); memcpy(&af_w, &af_wp_P2.v.f_A29[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[0] path=preserve-closure:P2/S30/A29[0]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A29[1], 8); memcpy(&af_w, &af_wp_P2.v.f_A29[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[1] path=preserve-closure:P2/S30/A29[1]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A29[2], 8); memcpy(&af_w, &af_wp_P2.v.f_A29[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[2] path=preserve-closure:P2/S30/A29[2]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A29[3], 8); memcpy(&af_w, &af_wp_P2.v.f_A29[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28[3] path=preserve-closure:P2/S30/A29[3]/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L31, 4); memcpy(&af_w, &af_wp_P3.v.f_L31, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=preserve-closure:P3/S33/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L32, 1); memcpy(&af_w, &af_wp_P3.v.f_L32, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P3/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L34, 4); memcpy(&af_w, &af_exp.f_L34, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L34 path=RET/S42/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_S37.f_L35, 4); memcpy(&af_w, &af_exp.f_S37.f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L35 path=RET/S42/S37/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_S37.f_L36, 4); memcpy(&af_w, &af_exp.f_S37.f_L36, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L36 path=RET/S42/S37/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L38, 2); memcpy(&af_w, &af_exp.f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L38 path=RET/S42/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A40[0], 2); memcpy(&af_w, &af_exp.f_A40[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L39[0] path=RET/S42/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A40[1], 2); memcpy(&af_w, &af_exp.f_A40[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L39[1] path=RET/S42/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A40[2], 2); memcpy(&af_w, &af_exp.f_A40[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L39[2] path=RET/S42/A40[2]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L41, 4); memcpy(&af_w, &af_exp.f_L41, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L41 path=RET/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L34, 4); memcpy(&af_w, &af_rc_cl.v.f_L34, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L34 path=cross:RET/S42/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S37.f_L35, 4); memcpy(&af_w, &af_rc_cl.v.f_S37.f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L35 path=cross:RET/S42/S37/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_S37.f_L36, 4); memcpy(&af_w, &af_rc_cl.v.f_S37.f_L36, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L36 path=cross:RET/S42/S37/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L38, 2); memcpy(&af_w, &af_rc_cl.v.f_L38, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L38 path=cross:RET/S42/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[0], 2); memcpy(&af_w, &af_rc_cl.v.f_A40[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L39[0] path=cross:RET/S42/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[1], 2); memcpy(&af_w, &af_rc_cl.v.f_A40[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L39[1] path=cross:RET/S42/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A40[2], 2); memcpy(&af_w, &af_rc_cl.v.f_A40[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L39[2] path=cross:RET/S42/A40[2]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L41, 4); memcpy(&af_w, &af_rc_cl.v.f_L41, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L41 path=cross:RET/S42/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
