/* AUTO-GENERATED two-direction oracle worker for case r3016-021. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;
extern af_arg_P2_t af_obs_P2;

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
    &ffi_type_sint8,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S6 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S6_el };

static ffi_type *af_ffi_S7_el[] = {
    &af_ffi_S6,
    NULL
};
static ffi_type af_ffi_S7 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S7_el };

static ffi_type *af_ffi_S10_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S10 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S10_el };

static ffi_type *af_ffi_S21_el[] = {
    &ffi_type_uint64,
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
static ffi_type af_ffi_S21 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S21_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S7, af_off);
        printf("FL S7 %zu %u\n", (size_t)af_ffi_S7.size, (unsigned)af_ffi_S7.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S7.elements[af_i] != NULL) {
                printf("FO S7 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S7 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S21, af_off);
        printf("FL S21 %zu %u\n", (size_t)af_ffi_S21.size, (unsigned)af_ffi_S21.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S21.elements[af_i] != NULL) {
                printf("FO S21 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S21 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2) {
    af_R_t af_r;
    af_r.f_A12[0] = (uint64_t)((p_P1) + (p_P0.f_S6.f_L4));
    af_r.f_A12[1] = (uint64_t)(p_P0.f_S6.f_L4);
    af_r.f_A12[2] = (uint64_t)(p_P0.f_S6.f_L3);
    af_r.f_A12[3] = (uint64_t)((p_P2.f_L9) + (2));
    af_r.f_A14[0] = (double)(p_P2.f_L9);
    af_r.f_A14[1] = (double)((p_P0.f_S6.f_L5) + (2));
    af_r.f_L15 = (uint64_t)(p_P2.f_L9);
    af_r.f_L16 = (double)((p_P0.f_S6.f_A2[1]) + (1));
    af_r.f_A18[0] = (float)(p_P0.f_S6.f_L5);
    af_r.f_A18[1] = (float)((p_P0.f_S6.f_L3) + (3));
    af_r.f_A20[0] = (int32_t)((p_P0.f_S6.f_L5) + (3));
    af_r.f_A20[1] = (int32_t)((p_P2.f_L9) + (p_P0.f_S6.f_L4));
    af_r.f_A20[2] = (int32_t)((p_P0.f_S6.f_L3) + (3));
    af_r.f_A20[3] = (int32_t)(p_P0.f_S6.f_L0);
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S6.f_L0, &af_b, 1); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_S6.f_A2[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_S6.f_A2[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S6.f_A2[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_S6.f_L3, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S6.f_L4, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S6.f_L5, &af_b, 2); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000008ULL; memcpy(&(*dst).f_L9, &af_b, 4); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2) {
    return af_native_fn(p_P0, p_P1, p_P2);
}

static void af_closure_cb(ffi_cif *cif, void *out, void **args, void *ctx) {
    (void)cif; (void)ctx;
    af_arg_P0_t l_P0;
    af_arg_P1_t l_P1;
    af_arg_P2_t l_P2;
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    memcpy(&l_P2, args[2], sizeof(l_P2));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r3016-021\n");
    af_native_dump_layout(stdout);
    af_emit_ffi_layout();

    struct af_w_P0 { uint64_t g0; af_arg_P0_t v; uint64_t g1; };
    static struct af_w_P0 af_wc_P0, af_wl_P0, af_wp_P0;
    struct af_w_P1 { uint64_t g0; af_arg_P1_t v; uint64_t g1; };
    static struct af_w_P1 af_wc_P1, af_wl_P1, af_wp_P1;
    struct af_w_P2 { uint64_t g0; af_arg_P2_t v; uint64_t g1; };
    static struct af_w_P2 af_wc_P2, af_wl_P2, af_wp_P2;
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
    af_wc_P0.g0 = af_guard_magic("arg:P0:call:g0"); af_wc_P0.g1 = af_guard_magic("arg:P0:call:g1");
    af_wl_P0.g0 = af_guard_magic("arg:P0:closure:g0"); af_wl_P0.g1 = af_guard_magic("arg:P0:closure:g1");
    af_wp_P0.g0 = af_guard_magic("arg:P0:pristine:g0"); af_wp_P0.g1 = af_guard_magic("arg:P0:pristine:g1");
    af_wc_P1.g0 = af_guard_magic("arg:P1:call:g0"); af_wc_P1.g1 = af_guard_magic("arg:P1:call:g1");
    af_wl_P1.g0 = af_guard_magic("arg:P1:closure:g0"); af_wl_P1.g1 = af_guard_magic("arg:P1:closure:g1");
    af_wp_P1.g0 = af_guard_magic("arg:P1:pristine:g0"); af_wp_P1.g1 = af_guard_magic("arg:P1:pristine:g1");
    af_wc_P2.g0 = af_guard_magic("arg:P2:call:g0"); af_wc_P2.g1 = af_guard_magic("arg:P2:call:g1");
    af_wl_P2.g0 = af_guard_magic("arg:P2:closure:g0"); af_wl_P2.g1 = af_guard_magic("arg:P2:closure:g1");
    af_wp_P2.g0 = af_guard_magic("arg:P2:pristine:g0"); af_wp_P2.g1 = af_guard_magic("arg:P2:pristine:g1");
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_S7;
    af_argtypes[1] = &ffi_type_double;
    af_argtypes[2] = &af_ffi_S10;
    af_argtypes[3] = NULL;
    ffi_type *af_rtype = &af_ffi_S21;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 3, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_vals[2] = &af_wc_P2.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A12[0], 8); memcpy(&af_w, &af_exp.f_A12[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L11[0] path=RET/S21/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A12[1], 8); memcpy(&af_w, &af_exp.f_A12[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L11[1] path=RET/S21/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A12[2], 8); memcpy(&af_w, &af_exp.f_A12[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L11[2] path=RET/S21/A12[2]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A12[3], 8); memcpy(&af_w, &af_exp.f_A12[3], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L11[3] path=RET/S21/A12[3]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A14[0], 8); memcpy(&af_w, &af_exp.f_A14[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L13[0] path=RET/S21/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A14[1], 8); memcpy(&af_w, &af_exp.f_A14[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L13[1] path=RET/S21/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L15, 8); memcpy(&af_w, &af_exp.f_L15, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L15 path=RET/S21/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L16, 8); memcpy(&af_w, &af_exp.f_L16, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L16 path=RET/S21/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A18[0], 4); memcpy(&af_w, &af_exp.f_A18[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L17[0] path=RET/S21/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A18[1], 4); memcpy(&af_w, &af_exp.f_A18[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L17[1] path=RET/S21/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A20[0], 4); memcpy(&af_w, &af_exp.f_A20[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L19[0] path=RET/S21/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A20[1], 4); memcpy(&af_w, &af_exp.f_A20[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L19[1] path=RET/S21/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A20[2], 4); memcpy(&af_w, &af_exp.f_A20[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L19[2] path=RET/S21/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A20[3], 4); memcpy(&af_w, &af_exp.f_A20[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L19[3] path=RET/S21/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    af_check_guard(af_wp_P0.g0, af_guard_magic("arg:P0:pristine:g0"), "direct", "arg:P0:pristine:g0", &n_direct);
    af_check_guard(af_wp_P0.g1, af_guard_magic("arg:P0:pristine:g1"), "direct", "arg:P0:pristine:g1", &n_direct);
    af_check_guard(af_wp_P1.g0, af_guard_magic("arg:P1:pristine:g0"), "direct", "arg:P1:pristine:g0", &n_direct);
    af_check_guard(af_wp_P1.g1, af_guard_magic("arg:P1:pristine:g1"), "direct", "arg:P1:pristine:g1", &n_direct);
    af_check_guard(af_wp_P2.g0, af_guard_magic("arg:P2:pristine:g0"), "direct", "arg:P2:pristine:g0", &n_direct);
    af_check_guard(af_wp_P2.g1, af_guard_magic("arg:P2:pristine:g1"), "direct", "arg:P2:pristine:g1", &n_direct);
    ffi_call(&af_cif, FFI_FN(af_native_fn), &af_rc_call.v, af_vals);
    af_check_guard(af_wc_P0.g0, af_guard_magic("arg:P0:call:g0"), "call", "arg:P0:call:g0", &n_call);
    af_check_guard(af_wc_P0.g1, af_guard_magic("arg:P0:call:g1"), "call", "arg:P0:call:g1", &n_call);
    af_check_guard(af_wc_P1.g0, af_guard_magic("arg:P1:call:g0"), "call", "arg:P1:call:g0", &n_call);
    af_check_guard(af_wc_P1.g1, af_guard_magic("arg:P1:call:g1"), "call", "arg:P1:call:g1", &n_call);
    af_check_guard(af_wc_P2.g0, af_guard_magic("arg:P2:call:g0"), "call", "arg:P2:call:g0", &n_call);
    af_check_guard(af_wc_P2.g1, af_guard_magic("arg:P2:call:g1"), "call", "arg:P2:call:g1", &n_call);
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_L0, 1); memcpy(&af_w, &af_wc_P0.v.f_S6.f_L0, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S7/S6/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_A2[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S6.f_A2[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=P0/S7/S6/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_A2[1], 4); memcpy(&af_w, &af_wc_P0.v.f_S6.f_A2[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[1] path=P0/S7/S6/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_A2[2], 4); memcpy(&af_w, &af_wc_P0.v.f_S6.f_A2[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[2] path=P0/S7/S6/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_L3, 4); memcpy(&af_w, &af_wc_P0.v.f_S6.f_L3, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P0/S7/S6/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_L4, 4); memcpy(&af_w, &af_wc_P0.v.f_S6.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P0/S7/S6/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_L5, 2); memcpy(&af_w, &af_wc_P0.v.f_S6.f_L5, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P0/S7/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wc_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P1/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L9, 4); memcpy(&af_w, &af_wc_P2.v.f_L9, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=P2/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S6.f_L0, 1); memcpy(&af_w, &af_wp_P0.v.f_S6.f_L0, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S7/S6/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S6.f_A2[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_A2[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=preserve:P0/S7/S6/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S6.f_A2[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_A2[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[1] path=preserve:P0/S7/S6/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S6.f_A2[2], 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_A2[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[2] path=preserve:P0/S7/S6/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S6.f_L3, 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_L3, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P0/S7/S6/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S6.f_L4, 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P0/S7/S6/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S6.f_L5, 2); memcpy(&af_w, &af_wp_P0.v.f_S6.f_L5, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P0/S7/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P1/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L9, 4); memcpy(&af_w, &af_wp_P2.v.f_L9, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=preserve:P2/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A12[0], 8); memcpy(&af_w, &af_exp.f_A12[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L11[0] path=RET/S21/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A12[1], 8); memcpy(&af_w, &af_exp.f_A12[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L11[1] path=RET/S21/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A12[2], 8); memcpy(&af_w, &af_exp.f_A12[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L11[2] path=RET/S21/A12[2]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A12[3], 8); memcpy(&af_w, &af_exp.f_A12[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L11[3] path=RET/S21/A12[3]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A14[0], 8); memcpy(&af_w, &af_exp.f_A14[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L13[0] path=RET/S21/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A14[1], 8); memcpy(&af_w, &af_exp.f_A14[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L13[1] path=RET/S21/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L15, 8); memcpy(&af_w, &af_exp.f_L15, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L15 path=RET/S21/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L16, 8); memcpy(&af_w, &af_exp.f_L16, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L16 path=RET/S21/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A18[0], 4); memcpy(&af_w, &af_exp.f_A18[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L17[0] path=RET/S21/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A18[1], 4); memcpy(&af_w, &af_exp.f_A18[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L17[1] path=RET/S21/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A20[0], 4); memcpy(&af_w, &af_exp.f_A20[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L19[0] path=RET/S21/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A20[1], 4); memcpy(&af_w, &af_exp.f_A20[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L19[1] path=RET/S21/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A20[2], 4); memcpy(&af_w, &af_exp.f_A20[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L19[2] path=RET/S21/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A20[3], 4); memcpy(&af_w, &af_exp.f_A20[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L19[3] path=RET/S21/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v);

    af_check_guard(af_wl_P0.g0, af_guard_magic("arg:P0:closure:g0"), "closure", "arg:P0:closure:g0", &n_clo);
    af_check_guard(af_wl_P0.g1, af_guard_magic("arg:P0:closure:g1"), "closure", "arg:P0:closure:g1", &n_clo);
    af_check_guard(af_wl_P1.g0, af_guard_magic("arg:P1:closure:g0"), "closure", "arg:P1:closure:g0", &n_clo);
    af_check_guard(af_wl_P1.g1, af_guard_magic("arg:P1:closure:g1"), "closure", "arg:P1:closure:g1", &n_clo);
    af_check_guard(af_wl_P2.g0, af_guard_magic("arg:P2:closure:g0"), "closure", "arg:P2:closure:g0", &n_clo);
    af_check_guard(af_wl_P2.g1, af_guard_magic("arg:P2:closure:g1"), "closure", "arg:P2:closure:g1", &n_clo);
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_L0, 1); memcpy(&af_w, &af_wl_P0.v.f_S6.f_L0, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S7/S6/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_A2[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S6.f_A2[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=P0/S7/S6/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_A2[1], 4); memcpy(&af_w, &af_wl_P0.v.f_S6.f_A2[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[1] path=P0/S7/S6/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_A2[2], 4); memcpy(&af_w, &af_wl_P0.v.f_S6.f_A2[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[2] path=P0/S7/S6/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_L3, 4); memcpy(&af_w, &af_wl_P0.v.f_S6.f_L3, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P0/S7/S6/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_L4, 4); memcpy(&af_w, &af_wl_P0.v.f_S6.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P0/S7/S6/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S6.f_L5, 2); memcpy(&af_w, &af_wl_P0.v.f_S6.f_L5, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P0/S7/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wl_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P1/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L9, 4); memcpy(&af_w, &af_wl_P2.v.f_L9, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=P2/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S6.f_L0, 1); memcpy(&af_w, &af_wp_P0.v.f_S6.f_L0, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S7/S6/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S6.f_A2[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_A2[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=preserve-closure:P0/S7/S6/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S6.f_A2[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_A2[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[1] path=preserve-closure:P0/S7/S6/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S6.f_A2[2], 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_A2[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[2] path=preserve-closure:P0/S7/S6/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S6.f_L3, 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_L3, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P0/S7/S6/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S6.f_L4, 4); memcpy(&af_w, &af_wp_P0.v.f_S6.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P0/S7/S6/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S6.f_L5, 2); memcpy(&af_w, &af_wp_P0.v.f_S6.f_L5, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P0/S7/S6/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P1/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L9, 4); memcpy(&af_w, &af_wp_P2.v.f_L9, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=preserve-closure:P2/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A12[0], 8); memcpy(&af_w, &af_exp.f_A12[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L11[0] path=RET/S21/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A12[1], 8); memcpy(&af_w, &af_exp.f_A12[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L11[1] path=RET/S21/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A12[2], 8); memcpy(&af_w, &af_exp.f_A12[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L11[2] path=RET/S21/A12[2]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A12[3], 8); memcpy(&af_w, &af_exp.f_A12[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L11[3] path=RET/S21/A12[3]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A14[0], 8); memcpy(&af_w, &af_exp.f_A14[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L13[0] path=RET/S21/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A14[1], 8); memcpy(&af_w, &af_exp.f_A14[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L13[1] path=RET/S21/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L15, 8); memcpy(&af_w, &af_exp.f_L15, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L15 path=RET/S21/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L16, 8); memcpy(&af_w, &af_exp.f_L16, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L16 path=RET/S21/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A18[0], 4); memcpy(&af_w, &af_exp.f_A18[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L17[0] path=RET/S21/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A18[1], 4); memcpy(&af_w, &af_exp.f_A18[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L17[1] path=RET/S21/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A20[0], 4); memcpy(&af_w, &af_exp.f_A20[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L19[0] path=RET/S21/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A20[1], 4); memcpy(&af_w, &af_exp.f_A20[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L19[1] path=RET/S21/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A20[2], 4); memcpy(&af_w, &af_exp.f_A20[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L19[2] path=RET/S21/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A20[3], 4); memcpy(&af_w, &af_exp.f_A20[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L19[3] path=RET/S21/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A12[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A12[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L11[0] path=cross:RET/S21/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A12[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A12[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L11[1] path=cross:RET/S21/A12[1]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A12[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A12[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L11[2] path=cross:RET/S21/A12[2]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A12[3], 8); memcpy(&af_w, &af_rc_cl.v.f_A12[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L11[3] path=cross:RET/S21/A12[3]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A14[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A14[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L13[0] path=cross:RET/S21/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A14[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A14[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L13[1] path=cross:RET/S21/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L15, 8); memcpy(&af_w, &af_rc_cl.v.f_L15, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L15 path=cross:RET/S21/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L16, 8); memcpy(&af_w, &af_rc_cl.v.f_L16, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L16 path=cross:RET/S21/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A18[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A18[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L17[0] path=cross:RET/S21/A18[0]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A18[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A18[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L17[1] path=cross:RET/S21/A18[1]/L17 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A20[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A20[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L19[0] path=cross:RET/S21/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A20[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A20[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L19[1] path=cross:RET/S21/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A20[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A20[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L19[2] path=cross:RET/S21/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A20[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A20[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L19[3] path=cross:RET/S21/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
