/* AUTO-GENERATED two-direction oracle worker for case fixed-01-hfa-float4. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;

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

static ffi_type *af_ffi_HF4_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_HF4 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_HF4_el };

static ffi_type *af_ffi_RHF4_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_RHF4 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_RHF4_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_HF4, af_off);
        printf("FL HF4 %zu %u\n", (size_t)af_ffi_HF4.size, (unsigned)af_ffi_HF4.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_HF4.elements[af_i] != NULL) {
                printf("FO HF4 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=HF4 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_RHF4, af_off);
        printf("FL RHF4 %zu %u\n", (size_t)af_ffi_RHF4.size, (unsigned)af_ffi_RHF4.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_RHF4.elements[af_i] != NULL) {
                printf("FO RHF4 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=RHF4 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_R_t af_r;
    af_r.f_RH0 = (float)((p_P0.f_H0) + (1));
    af_r.f_RH1 = (float)((p_P0.f_H1) + (2));
    af_r.f_RH2 = (float)((p_P0.f_H2) + (3));
    af_r.f_RH3 = (float)((p_P0.f_H3) + (4));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_H0, &af_b, 4); }
    { uint64_t af_b = 0x0000000040100000ULL; memcpy(&(*dst).f_H1, &af_b, 4); }
    { uint64_t af_b = 0x0000000040480000ULL; memcpy(&(*dst).f_H2, &af_b, 4); }
    { uint64_t af_b = 0x0000000040900000ULL; memcpy(&(*dst).f_H3, &af_b, 4); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000041200000ULL; memcpy(&(*dst), &af_b, 4); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    return af_native_fn(p_P0, p_P1);
}

static void af_closure_cb(ffi_cif *cif, void *out, void **args, void *ctx) {
    (void)cif; (void)ctx;
    af_arg_P0_t l_P0;
    af_arg_P1_t l_P1;
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    return ((af_closure_fn_t)code)(p_P0, p_P1);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE fixed-01-hfa-float4\n");
    af_native_dump_layout(stdout);
    af_emit_ffi_layout();

    struct af_w_P0 { uint64_t g0; af_arg_P0_t v; uint64_t g1; };
    static struct af_w_P0 af_wc_P0, af_wl_P0, af_wp_P0;
    struct af_w_P1 { uint64_t g0; af_arg_P1_t v; uint64_t g1; };
    static struct af_w_P1 af_wc_P1, af_wl_P1, af_wp_P1;
    struct af_rc_w { uint64_t g0; af_R_t v; uint64_t g1; };
    static struct af_rc_w af_rc_call, af_rc_cl;
    af_load_P0(&af_wc_P0.v);
    af_load_P0(&af_wl_P0.v);
    af_load_P0(&af_wp_P0.v);
    af_load_P1(&af_wc_P1.v);
    af_load_P1(&af_wl_P1.v);
    af_load_P1(&af_wp_P1.v);
    af_wc_P0.g0 = af_guard_magic("arg:P0:call:g0"); af_wc_P0.g1 = af_guard_magic("arg:P0:call:g1");
    af_wl_P0.g0 = af_guard_magic("arg:P0:closure:g0"); af_wl_P0.g1 = af_guard_magic("arg:P0:closure:g1");
    af_wp_P0.g0 = af_guard_magic("arg:P0:pristine:g0"); af_wp_P0.g1 = af_guard_magic("arg:P0:pristine:g1");
    af_wc_P1.g0 = af_guard_magic("arg:P1:call:g0"); af_wc_P1.g1 = af_guard_magic("arg:P1:call:g1");
    af_wl_P1.g0 = af_guard_magic("arg:P1:closure:g0"); af_wl_P1.g1 = af_guard_magic("arg:P1:closure:g1");
    af_wp_P1.g0 = af_guard_magic("arg:P1:pristine:g0"); af_wp_P1.g1 = af_guard_magic("arg:P1:pristine:g1");
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_HF4;
    af_argtypes[1] = &ffi_type_float;
    af_argtypes[2] = NULL;
    ffi_type *af_rtype = &af_ffi_RHF4;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 2, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_RH0, 4); memcpy(&af_w, &af_exp.f_RH0, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=RH0 path=RET/RHF4/RH0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_RH1, 4); memcpy(&af_w, &af_exp.f_RH1, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=RH1 path=RET/RHF4/RH1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_RH2, 4); memcpy(&af_w, &af_exp.f_RH2, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=RH2 path=RET/RHF4/RH2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_RH3, 4); memcpy(&af_w, &af_exp.f_RH3, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=RH3 path=RET/RHF4/RH3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    af_check_guard(af_wp_P0.g0, af_guard_magic("arg:P0:pristine:g0"), "direct", "arg:P0:pristine:g0", &n_direct);
    af_check_guard(af_wp_P0.g1, af_guard_magic("arg:P0:pristine:g1"), "direct", "arg:P0:pristine:g1", &n_direct);
    af_check_guard(af_wp_P1.g0, af_guard_magic("arg:P1:pristine:g0"), "direct", "arg:P1:pristine:g0", &n_direct);
    af_check_guard(af_wp_P1.g1, af_guard_magic("arg:P1:pristine:g1"), "direct", "arg:P1:pristine:g1", &n_direct);
    ffi_call(&af_cif, FFI_FN(af_native_fn), &af_rc_call.v, af_vals);
    af_check_guard(af_wc_P0.g0, af_guard_magic("arg:P0:call:g0"), "call", "arg:P0:call:g0", &n_call);
    af_check_guard(af_wc_P0.g1, af_guard_magic("arg:P0:call:g1"), "call", "arg:P0:call:g1", &n_call);
    af_check_guard(af_wc_P1.g0, af_guard_magic("arg:P1:call:g0"), "call", "arg:P1:call:g0", &n_call);
    af_check_guard(af_wc_P1.g1, af_guard_magic("arg:P1:call:g1"), "call", "arg:P1:call:g1", &n_call);
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_H0, 4); memcpy(&af_w, &af_wc_P0.v.f_H0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=H0 path=P0/HF4/H0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_H1, 4); memcpy(&af_w, &af_wc_P0.v.f_H1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=H1 path=P0/HF4/H1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_H2, 4); memcpy(&af_w, &af_wc_P0.v.f_H2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=H2 path=P0/HF4/H2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_H3, 4); memcpy(&af_w, &af_wc_P0.v.f_H3, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=H3 path=P0/HF4/H3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 4); memcpy(&af_w, &af_wc_P1.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=PF path=P1/PF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_H0, 4); memcpy(&af_w, &af_wp_P0.v.f_H0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=H0 path=preserve:P0/HF4/H0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_H1, 4); memcpy(&af_w, &af_wp_P0.v.f_H1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=H1 path=preserve:P0/HF4/H1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_H2, 4); memcpy(&af_w, &af_wp_P0.v.f_H2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=H2 path=preserve:P0/HF4/H2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_H3, 4); memcpy(&af_w, &af_wp_P0.v.f_H3, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=H3 path=preserve:P0/HF4/H3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 4); memcpy(&af_w, &af_wp_P1.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=PF path=preserve:P1/PF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_RH0, 4); memcpy(&af_w, &af_exp.f_RH0, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=RH0 path=RET/RHF4/RH0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_RH1, 4); memcpy(&af_w, &af_exp.f_RH1, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=RH1 path=RET/RHF4/RH1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_RH2, 4); memcpy(&af_w, &af_exp.f_RH2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=RH2 path=RET/RHF4/RH2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_RH3, 4); memcpy(&af_w, &af_exp.f_RH3, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=RH3 path=RET/RHF4/RH3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v);

    af_check_guard(af_wl_P0.g0, af_guard_magic("arg:P0:closure:g0"), "closure", "arg:P0:closure:g0", &n_clo);
    af_check_guard(af_wl_P0.g1, af_guard_magic("arg:P0:closure:g1"), "closure", "arg:P0:closure:g1", &n_clo);
    af_check_guard(af_wl_P1.g0, af_guard_magic("arg:P1:closure:g0"), "closure", "arg:P1:closure:g0", &n_clo);
    af_check_guard(af_wl_P1.g1, af_guard_magic("arg:P1:closure:g1"), "closure", "arg:P1:closure:g1", &n_clo);
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_H0, 4); memcpy(&af_w, &af_wl_P0.v.f_H0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=H0 path=P0/HF4/H0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_H1, 4); memcpy(&af_w, &af_wl_P0.v.f_H1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=H1 path=P0/HF4/H1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_H2, 4); memcpy(&af_w, &af_wl_P0.v.f_H2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=H2 path=P0/HF4/H2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_H3, 4); memcpy(&af_w, &af_wl_P0.v.f_H3, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=H3 path=P0/HF4/H3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 4); memcpy(&af_w, &af_wl_P1.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=PF path=P1/PF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_H0, 4); memcpy(&af_w, &af_wp_P0.v.f_H0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=H0 path=preserve-closure:P0/HF4/H0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_H1, 4); memcpy(&af_w, &af_wp_P0.v.f_H1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=H1 path=preserve-closure:P0/HF4/H1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_H2, 4); memcpy(&af_w, &af_wp_P0.v.f_H2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=H2 path=preserve-closure:P0/HF4/H2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_H3, 4); memcpy(&af_w, &af_wp_P0.v.f_H3, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=H3 path=preserve-closure:P0/HF4/H3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 4); memcpy(&af_w, &af_wp_P1.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=PF path=preserve-closure:P1/PF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_RH0, 4); memcpy(&af_w, &af_exp.f_RH0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=RH0 path=RET/RHF4/RH0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_RH1, 4); memcpy(&af_w, &af_exp.f_RH1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=RH1 path=RET/RHF4/RH1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_RH2, 4); memcpy(&af_w, &af_exp.f_RH2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=RH2 path=RET/RHF4/RH2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_RH3, 4); memcpy(&af_w, &af_exp.f_RH3, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=RH3 path=RET/RHF4/RH3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_RH0, 4); memcpy(&af_w, &af_rc_cl.v.f_RH0, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=RH0 path=cross:RET/RHF4/RH0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_RH1, 4); memcpy(&af_w, &af_rc_cl.v.f_RH1, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=RH1 path=cross:RET/RHF4/RH1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_RH2, 4); memcpy(&af_w, &af_rc_cl.v.f_RH2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=RH2 path=cross:RET/RHF4/RH2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_RH3, 4); memcpy(&af_w, &af_rc_cl.v.f_RH3, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=RH3 path=cross:RET/RHF4/RH3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
