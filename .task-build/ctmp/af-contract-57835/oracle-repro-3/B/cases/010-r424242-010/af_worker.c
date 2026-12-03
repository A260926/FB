/* AUTO-GENERATED two-direction oracle worker for case r424242-010. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;
extern af_arg_P2_t af_obs_P2;
extern af_arg_P3_t af_obs_P3;
extern af_arg_P4_t af_obs_P4;
extern af_arg_P5_t af_obs_P5;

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

static ffi_type *af_ffi_S1_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S1 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S1_el };

static ffi_type *af_ffi_S17_el[] = {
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
static ffi_type af_ffi_S17 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S17_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S1, af_off);
        printf("FL S1 %zu %u\n", (size_t)af_ffi_S1.size, (unsigned)af_ffi_S1.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S1.elements[af_i] != NULL) {
                printf("FO S1 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S1 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5) {
    af_R_t af_r;
    af_r.f_A8[0] = (uint64_t)(p_P3);
    af_r.f_A8[1] = (uint64_t)(p_P2);
    af_r.f_A8[2] = (uint64_t)((p_P3) + (p_P5));
    af_r.f_A10[0] = (double)(p_P1);
    af_r.f_A10[1] = (double)((p_P4) + (3));
    af_r.f_A10[2] = (double)((p_P2) + (p_P5));
    af_r.f_L11 = (uint64_t)((p_P2) + (1));
    af_r.f_L12 = (double)(p_P4);
    af_r.f_A14[0] = (float)((p_P0.f_L0) + (p_P5));
    af_r.f_A14[1] = (float)((p_P5) + (2));
    af_r.f_A16[0] = (int32_t)(p_P1);
    af_r.f_A16[1] = (int32_t)(p_P1);
    af_r.f_A16[2] = (int32_t)((p_P1) + (3));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_L0, &af_b, 4); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 4); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5);
}

static void af_closure_cb(ffi_cif *cif, void *out, void **args, void *ctx) {
    (void)cif; (void)ctx;
    af_arg_P0_t l_P0;
    af_arg_P1_t l_P1;
    af_arg_P2_t l_P2;
    af_arg_P3_t l_P3;
    af_arg_P4_t l_P4;
    af_arg_P5_t l_P5;
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    memcpy(&l_P2, args[2], sizeof(l_P2));
    memcpy(&l_P3, args[3], sizeof(l_P3));
    memcpy(&l_P4, args[4], sizeof(l_P4));
    memcpy(&l_P5, args[5], sizeof(l_P5));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4, l_P5);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r424242-010\n");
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
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_S1;
    af_argtypes[1] = &ffi_type_uint64;
    af_argtypes[2] = &ffi_type_uint64;
    af_argtypes[3] = &ffi_type_sint32;
    af_argtypes[4] = &ffi_type_sint32;
    af_argtypes[5] = &ffi_type_sint32;
    af_argtypes[6] = NULL;
    ffi_type *af_rtype = &af_ffi_S17;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 6, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_vals[2] = &af_wc_P2.v;
    af_vals[3] = &af_wc_P3.v;
    af_vals[4] = &af_wc_P4.v;
    af_vals[5] = &af_wc_P5.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A8[0], 8); memcpy(&af_w, &af_exp.f_A8[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L7[0] path=RET/S17/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A8[1], 8); memcpy(&af_w, &af_exp.f_A8[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L7[1] path=RET/S17/A8[1]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A8[2], 8); memcpy(&af_w, &af_exp.f_A8[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L7[2] path=RET/S17/A8[2]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A10[0], 8); memcpy(&af_w, &af_exp.f_A10[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L9[0] path=RET/S17/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A10[1], 8); memcpy(&af_w, &af_exp.f_A10[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L9[1] path=RET/S17/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A10[2], 8); memcpy(&af_w, &af_exp.f_A10[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L9[2] path=RET/S17/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L11, 8); memcpy(&af_w, &af_exp.f_L11, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L11 path=RET/S17/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L12, 8); memcpy(&af_w, &af_exp.f_L12, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L12 path=RET/S17/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A14[0], 4); memcpy(&af_w, &af_exp.f_A14[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L13[0] path=RET/S17/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A14[1], 4); memcpy(&af_w, &af_exp.f_A14[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L13[1] path=RET/S17/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A16[0], 4); memcpy(&af_w, &af_exp.f_A16[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L15[0] path=RET/S17/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A16[1], 4); memcpy(&af_w, &af_exp.f_A16[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L15[1] path=RET/S17/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A16[2], 4); memcpy(&af_w, &af_exp.f_A16[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L15[2] path=RET/S17/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 4); memcpy(&af_w, &af_wc_P0.v.f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S1/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wc_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P1/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 8); memcpy(&af_w, &af_wc_P2.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P2/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 4); memcpy(&af_w, &af_wc_P3.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P3/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wc_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P4/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 4); memcpy(&af_w, &af_wc_P5.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=P5/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_L0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S1/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P1/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v, 8); memcpy(&af_w, &af_wp_P2.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P2/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v, 4); memcpy(&af_w, &af_wp_P3.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P3/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P4/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v, 4); memcpy(&af_w, &af_wp_P5.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=preserve:P5/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A8[0], 8); memcpy(&af_w, &af_exp.f_A8[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L7[0] path=RET/S17/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A8[1], 8); memcpy(&af_w, &af_exp.f_A8[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L7[1] path=RET/S17/A8[1]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A8[2], 8); memcpy(&af_w, &af_exp.f_A8[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L7[2] path=RET/S17/A8[2]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A10[0], 8); memcpy(&af_w, &af_exp.f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L9[0] path=RET/S17/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A10[1], 8); memcpy(&af_w, &af_exp.f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L9[1] path=RET/S17/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A10[2], 8); memcpy(&af_w, &af_exp.f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L9[2] path=RET/S17/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L11, 8); memcpy(&af_w, &af_exp.f_L11, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L11 path=RET/S17/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L12, 8); memcpy(&af_w, &af_exp.f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L12 path=RET/S17/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A14[0], 4); memcpy(&af_w, &af_exp.f_A14[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L13[0] path=RET/S17/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A14[1], 4); memcpy(&af_w, &af_exp.f_A14[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L13[1] path=RET/S17/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A16[0], 4); memcpy(&af_w, &af_exp.f_A16[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L15[0] path=RET/S17/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A16[1], 4); memcpy(&af_w, &af_exp.f_A16[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L15[1] path=RET/S17/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A16[2], 4); memcpy(&af_w, &af_exp.f_A16[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L15[2] path=RET/S17/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v, af_wl_P5.v);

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
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 4); memcpy(&af_w, &af_wl_P0.v.f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S1/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wl_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P1/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2, 8); memcpy(&af_w, &af_wl_P2.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P2/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3, 4); memcpy(&af_w, &af_wl_P3.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P3/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 4); memcpy(&af_w, &af_wl_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P4/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5, 4); memcpy(&af_w, &af_wl_P5.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=P5/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L0, 4); memcpy(&af_w, &af_wp_P0.v.f_L0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S1/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P1/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v, 8); memcpy(&af_w, &af_wp_P2.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P2/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v, 4); memcpy(&af_w, &af_wp_P3.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P3/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 4); memcpy(&af_w, &af_wp_P4.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P4/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v, 4); memcpy(&af_w, &af_wp_P5.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=preserve-closure:P5/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A8[0], 8); memcpy(&af_w, &af_exp.f_A8[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L7[0] path=RET/S17/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A8[1], 8); memcpy(&af_w, &af_exp.f_A8[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L7[1] path=RET/S17/A8[1]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A8[2], 8); memcpy(&af_w, &af_exp.f_A8[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L7[2] path=RET/S17/A8[2]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A10[0], 8); memcpy(&af_w, &af_exp.f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L9[0] path=RET/S17/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A10[1], 8); memcpy(&af_w, &af_exp.f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L9[1] path=RET/S17/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A10[2], 8); memcpy(&af_w, &af_exp.f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L9[2] path=RET/S17/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L11, 8); memcpy(&af_w, &af_exp.f_L11, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L11 path=RET/S17/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L12, 8); memcpy(&af_w, &af_exp.f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L12 path=RET/S17/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A14[0], 4); memcpy(&af_w, &af_exp.f_A14[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L13[0] path=RET/S17/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A14[1], 4); memcpy(&af_w, &af_exp.f_A14[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L13[1] path=RET/S17/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A16[0], 4); memcpy(&af_w, &af_exp.f_A16[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L15[0] path=RET/S17/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A16[1], 4); memcpy(&af_w, &af_exp.f_A16[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L15[1] path=RET/S17/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A16[2], 4); memcpy(&af_w, &af_exp.f_A16[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L15[2] path=RET/S17/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A8[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A8[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L7[0] path=cross:RET/S17/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A8[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A8[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L7[1] path=cross:RET/S17/A8[1]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A8[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A8[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L7[2] path=cross:RET/S17/A8[2]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A10[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L9[0] path=cross:RET/S17/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A10[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L9[1] path=cross:RET/S17/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A10[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L9[2] path=cross:RET/S17/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L11, 8); memcpy(&af_w, &af_rc_cl.v.f_L11, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L11 path=cross:RET/S17/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L12, 8); memcpy(&af_w, &af_rc_cl.v.f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L12 path=cross:RET/S17/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A14[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A14[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L13[0] path=cross:RET/S17/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A14[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A14[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L13[1] path=cross:RET/S17/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A16[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A16[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L15[0] path=cross:RET/S17/A16[0]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A16[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A16[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L15[1] path=cross:RET/S17/A16[1]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A16[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A16[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L15[2] path=cross:RET/S17/A16[2]/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
