/* AUTO-GENERATED two-direction oracle worker for case fixed-04-mixed-nested. */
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

static ffi_type *af_ffi_iINNER_el[] = {
    &ffi_type_sint32,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_iINNER = { 0, 0, FFI_TYPE_STRUCT, af_ffi_iINNER_el };

static ffi_type *af_ffi_iMIX_el[] = {
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_float,
    &af_ffi_iINNER,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_iMIX = { 0, 0, FFI_TYPE_STRUCT, af_ffi_iMIX_el };

static ffi_type *af_ffi_rINNER_el[] = {
    &ffi_type_sint32,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_rINNER = { 0, 0, FFI_TYPE_STRUCT, af_ffi_rINNER_el };

static ffi_type *af_ffi_rMIX_el[] = {
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_float,
    &af_ffi_rINNER,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_rMIX = { 0, 0, FFI_TYPE_STRUCT, af_ffi_rMIX_el };

static void af_emit_ffi_layout(void) {
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_iMIX, af_off);
        printf("FL iMIX %zu %u\n", (size_t)af_ffi_iMIX.size, (unsigned)af_ffi_iMIX.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_iMIX.elements[af_i] != NULL) {
                printf("FO iMIX %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=iMIX path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_iINNER, af_off);
        printf("FL iINNER %zu %u\n", (size_t)af_ffi_iINNER.size, (unsigned)af_ffi_iINNER.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_iINNER.elements[af_i] != NULL) {
                printf("FO iINNER %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=iINNER path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_rMIX, af_off);
        printf("FL rMIX %zu %u\n", (size_t)af_ffi_rMIX.size, (unsigned)af_ffi_rMIX.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_rMIX.elements[af_i] != NULL) {
                printf("FO rMIX %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=rMIX path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_rINNER, af_off);
        printf("FL rINNER %zu %u\n", (size_t)af_ffi_rINNER.size, (unsigned)af_ffi_rINNER.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_rINNER.elements[af_i] != NULL) {
                printf("FO rINNER %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=rINNER path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1) {
    af_R_t af_r;
    af_r.f_rM8 = (int8_t)(p_P0.f_iM8);
    af_r.f_rM16 = (uint16_t)(p_P0.f_iM16);
    af_r.f_rM32 = (int32_t)(p_P0.f_iM32);
    af_r.f_rMF = (float)(p_P0.f_iMF);
    af_r.f_rINNER.f_rNI = (int32_t)(p_P0.f_iINNER.f_iNI);
    af_r.f_rINNER.f_rNF = (float)((p_P0.f_iINNER.f_iNF) + (1));
    af_r.f_rM64 = (uint64_t)(p_P1);
    af_r.f_rMD = (double)(p_P0.f_iMD);
    af_r.f_rMA[0] = (uint16_t)(p_P0.f_iMA[0]);
    af_r.f_rMA[1] = (uint16_t)(p_P0.f_iMA[1]);
    af_r.f_rMB = (int8_t)((p_P0.f_iMB) + (1));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_iM8, &af_b, 1); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_iM16, &af_b, 2); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_iM32, &af_b, 4); }
    { uint64_t af_b = 0x0000000041fd0000ULL; memcpy(&(*dst).f_iMF, &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_iINNER.f_iNI, &af_b, 4); }
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_iINNER.f_iNF, &af_b, 4); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_iM64, &af_b, 8); }
    { uint64_t af_b = 0x4040200000000000ULL; memcpy(&(*dst).f_iMD, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000102ULL; memcpy(&(*dst).f_iMA[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000304ULL; memcpy(&(*dst).f_iMA[1], &af_b, 2); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_iMB, &af_b, 1); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0fedcba987654321ULL; memcpy(&(*dst), &af_b, 8); }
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
    printf("AFCASE fixed-04-mixed-nested\n");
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
    af_argtypes[0] = &af_ffi_iMIX;
    af_argtypes[1] = &ffi_type_uint64;
    af_argtypes[2] = NULL;
    ffi_type *af_rtype = &af_ffi_rMIX;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 2, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rM8, 1); memcpy(&af_w, &af_exp.f_rM8, 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rM8 path=RET/rMIX/rM8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rM16, 2); memcpy(&af_w, &af_exp.f_rM16, 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rM16 path=RET/rMIX/rM16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rM32, 4); memcpy(&af_w, &af_exp.f_rM32, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rM32 path=RET/rMIX/rM32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rMF, 4); memcpy(&af_w, &af_exp.f_rMF, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rMF path=RET/rMIX/rMF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rINNER.f_rNI, 4); memcpy(&af_w, &af_exp.f_rINNER.f_rNI, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rNI path=RET/rMIX/rINNER/rNI want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rINNER.f_rNF, 4); memcpy(&af_w, &af_exp.f_rINNER.f_rNF, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rNF path=RET/rMIX/rINNER/rNF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rM64, 8); memcpy(&af_w, &af_exp.f_rM64, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rM64 path=RET/rMIX/rM64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rMD, 8); memcpy(&af_w, &af_exp.f_rMD, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rMD path=RET/rMIX/rMD want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rMA[0], 2); memcpy(&af_w, &af_exp.f_rMA[0], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rMAE[0] path=RET/rMIX/rMA[0]/rMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rMA[1], 2); memcpy(&af_w, &af_exp.f_rMA[1], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rMAE[1] path=RET/rMIX/rMA[1]/rMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_rMB, 1); memcpy(&af_w, &af_exp.f_rMB, 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=rMB path=RET/rMIX/rMB want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iM8, 1); memcpy(&af_w, &af_wc_P0.v.f_iM8, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iM8 path=P0/iMIX/iM8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iM16, 2); memcpy(&af_w, &af_wc_P0.v.f_iM16, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iM16 path=P0/iMIX/iM16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iM32, 4); memcpy(&af_w, &af_wc_P0.v.f_iM32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iM32 path=P0/iMIX/iM32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMF, 4); memcpy(&af_w, &af_wc_P0.v.f_iMF, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMF path=P0/iMIX/iMF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iINNER.f_iNI, 4); memcpy(&af_w, &af_wc_P0.v.f_iINNER.f_iNI, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iNI path=P0/iMIX/iINNER/iNI want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iINNER.f_iNF, 4); memcpy(&af_w, &af_wc_P0.v.f_iINNER.f_iNF, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iNF path=P0/iMIX/iINNER/iNF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iM64, 8); memcpy(&af_w, &af_wc_P0.v.f_iM64, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iM64 path=P0/iMIX/iM64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMD, 8); memcpy(&af_w, &af_wc_P0.v.f_iMD, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMD path=P0/iMIX/iMD want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMA[0], 2); memcpy(&af_w, &af_wc_P0.v.f_iMA[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMAE[0] path=P0/iMIX/iMA[0]/iMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMA[1], 2); memcpy(&af_w, &af_wc_P0.v.f_iMA[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMAE[1] path=P0/iMIX/iMA[1]/iMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMB, 1); memcpy(&af_w, &af_wc_P0.v.f_iMB, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMB path=P0/iMIX/iMB want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wc_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iPU path=P1/iPU want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iM8, 1); memcpy(&af_w, &af_wp_P0.v.f_iM8, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iM8 path=preserve:P0/iMIX/iM8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iM16, 2); memcpy(&af_w, &af_wp_P0.v.f_iM16, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iM16 path=preserve:P0/iMIX/iM16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iM32, 4); memcpy(&af_w, &af_wp_P0.v.f_iM32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iM32 path=preserve:P0/iMIX/iM32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iMF, 4); memcpy(&af_w, &af_wp_P0.v.f_iMF, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMF path=preserve:P0/iMIX/iMF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iINNER.f_iNI, 4); memcpy(&af_w, &af_wp_P0.v.f_iINNER.f_iNI, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iNI path=preserve:P0/iMIX/iINNER/iNI want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iINNER.f_iNF, 4); memcpy(&af_w, &af_wp_P0.v.f_iINNER.f_iNF, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iNF path=preserve:P0/iMIX/iINNER/iNF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iM64, 8); memcpy(&af_w, &af_wp_P0.v.f_iM64, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iM64 path=preserve:P0/iMIX/iM64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iMD, 8); memcpy(&af_w, &af_wp_P0.v.f_iMD, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMD path=preserve:P0/iMIX/iMD want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iMA[0], 2); memcpy(&af_w, &af_wp_P0.v.f_iMA[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMAE[0] path=preserve:P0/iMIX/iMA[0]/iMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iMA[1], 2); memcpy(&af_w, &af_wp_P0.v.f_iMA[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMAE[1] path=preserve:P0/iMIX/iMA[1]/iMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_iMB, 1); memcpy(&af_w, &af_wp_P0.v.f_iMB, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iMB path=preserve:P0/iMIX/iMB want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=iPU path=preserve:P1/iPU want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rM8, 1); memcpy(&af_w, &af_exp.f_rM8, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rM8 path=RET/rMIX/rM8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rM16, 2); memcpy(&af_w, &af_exp.f_rM16, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rM16 path=RET/rMIX/rM16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rM32, 4); memcpy(&af_w, &af_exp.f_rM32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rM32 path=RET/rMIX/rM32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMF, 4); memcpy(&af_w, &af_exp.f_rMF, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rMF path=RET/rMIX/rMF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rINNER.f_rNI, 4); memcpy(&af_w, &af_exp.f_rINNER.f_rNI, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rNI path=RET/rMIX/rINNER/rNI want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rINNER.f_rNF, 4); memcpy(&af_w, &af_exp.f_rINNER.f_rNF, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rNF path=RET/rMIX/rINNER/rNF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rM64, 8); memcpy(&af_w, &af_exp.f_rM64, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rM64 path=RET/rMIX/rM64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMD, 8); memcpy(&af_w, &af_exp.f_rMD, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rMD path=RET/rMIX/rMD want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMA[0], 2); memcpy(&af_w, &af_exp.f_rMA[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rMAE[0] path=RET/rMIX/rMA[0]/rMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMA[1], 2); memcpy(&af_w, &af_exp.f_rMA[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rMAE[1] path=RET/rMIX/rMA[1]/rMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMB, 1); memcpy(&af_w, &af_exp.f_rMB, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=rMB path=RET/rMIX/rMB want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iM8, 1); memcpy(&af_w, &af_wl_P0.v.f_iM8, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iM8 path=P0/iMIX/iM8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iM16, 2); memcpy(&af_w, &af_wl_P0.v.f_iM16, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iM16 path=P0/iMIX/iM16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iM32, 4); memcpy(&af_w, &af_wl_P0.v.f_iM32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iM32 path=P0/iMIX/iM32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMF, 4); memcpy(&af_w, &af_wl_P0.v.f_iMF, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMF path=P0/iMIX/iMF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iINNER.f_iNI, 4); memcpy(&af_w, &af_wl_P0.v.f_iINNER.f_iNI, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iNI path=P0/iMIX/iINNER/iNI want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iINNER.f_iNF, 4); memcpy(&af_w, &af_wl_P0.v.f_iINNER.f_iNF, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iNF path=P0/iMIX/iINNER/iNF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iM64, 8); memcpy(&af_w, &af_wl_P0.v.f_iM64, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iM64 path=P0/iMIX/iM64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMD, 8); memcpy(&af_w, &af_wl_P0.v.f_iMD, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMD path=P0/iMIX/iMD want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMA[0], 2); memcpy(&af_w, &af_wl_P0.v.f_iMA[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMAE[0] path=P0/iMIX/iMA[0]/iMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMA[1], 2); memcpy(&af_w, &af_wl_P0.v.f_iMA[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMAE[1] path=P0/iMIX/iMA[1]/iMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_iMB, 1); memcpy(&af_w, &af_wl_P0.v.f_iMB, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMB path=P0/iMIX/iMB want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wl_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iPU path=P1/iPU want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iM8, 1); memcpy(&af_w, &af_wp_P0.v.f_iM8, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iM8 path=preserve-closure:P0/iMIX/iM8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iM16, 2); memcpy(&af_w, &af_wp_P0.v.f_iM16, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iM16 path=preserve-closure:P0/iMIX/iM16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iM32, 4); memcpy(&af_w, &af_wp_P0.v.f_iM32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iM32 path=preserve-closure:P0/iMIX/iM32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iMF, 4); memcpy(&af_w, &af_wp_P0.v.f_iMF, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMF path=preserve-closure:P0/iMIX/iMF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iINNER.f_iNI, 4); memcpy(&af_w, &af_wp_P0.v.f_iINNER.f_iNI, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iNI path=preserve-closure:P0/iMIX/iINNER/iNI want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iINNER.f_iNF, 4); memcpy(&af_w, &af_wp_P0.v.f_iINNER.f_iNF, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iNF path=preserve-closure:P0/iMIX/iINNER/iNF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iM64, 8); memcpy(&af_w, &af_wp_P0.v.f_iM64, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iM64 path=preserve-closure:P0/iMIX/iM64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iMD, 8); memcpy(&af_w, &af_wp_P0.v.f_iMD, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMD path=preserve-closure:P0/iMIX/iMD want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iMA[0], 2); memcpy(&af_w, &af_wp_P0.v.f_iMA[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMAE[0] path=preserve-closure:P0/iMIX/iMA[0]/iMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iMA[1], 2); memcpy(&af_w, &af_wp_P0.v.f_iMA[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMAE[1] path=preserve-closure:P0/iMIX/iMA[1]/iMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_iMB, 1); memcpy(&af_w, &af_wp_P0.v.f_iMB, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iMB path=preserve-closure:P0/iMIX/iMB want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=iPU path=preserve-closure:P1/iPU want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rM8, 1); memcpy(&af_w, &af_exp.f_rM8, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rM8 path=RET/rMIX/rM8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rM16, 2); memcpy(&af_w, &af_exp.f_rM16, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rM16 path=RET/rMIX/rM16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rM32, 4); memcpy(&af_w, &af_exp.f_rM32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rM32 path=RET/rMIX/rM32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rMF, 4); memcpy(&af_w, &af_exp.f_rMF, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rMF path=RET/rMIX/rMF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rINNER.f_rNI, 4); memcpy(&af_w, &af_exp.f_rINNER.f_rNI, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rNI path=RET/rMIX/rINNER/rNI want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rINNER.f_rNF, 4); memcpy(&af_w, &af_exp.f_rINNER.f_rNF, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rNF path=RET/rMIX/rINNER/rNF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rM64, 8); memcpy(&af_w, &af_exp.f_rM64, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rM64 path=RET/rMIX/rM64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rMD, 8); memcpy(&af_w, &af_exp.f_rMD, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rMD path=RET/rMIX/rMD want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rMA[0], 2); memcpy(&af_w, &af_exp.f_rMA[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rMAE[0] path=RET/rMIX/rMA[0]/rMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rMA[1], 2); memcpy(&af_w, &af_exp.f_rMA[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rMAE[1] path=RET/rMIX/rMA[1]/rMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_rMB, 1); memcpy(&af_w, &af_exp.f_rMB, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=rMB path=RET/rMIX/rMB want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rM8, 1); memcpy(&af_w, &af_rc_cl.v.f_rM8, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rM8 path=cross:RET/rMIX/rM8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rM16, 2); memcpy(&af_w, &af_rc_cl.v.f_rM16, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rM16 path=cross:RET/rMIX/rM16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rM32, 4); memcpy(&af_w, &af_rc_cl.v.f_rM32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rM32 path=cross:RET/rMIX/rM32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMF, 4); memcpy(&af_w, &af_rc_cl.v.f_rMF, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rMF path=cross:RET/rMIX/rMF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rINNER.f_rNI, 4); memcpy(&af_w, &af_rc_cl.v.f_rINNER.f_rNI, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rNI path=cross:RET/rMIX/rINNER/rNI want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rINNER.f_rNF, 4); memcpy(&af_w, &af_rc_cl.v.f_rINNER.f_rNF, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rNF path=cross:RET/rMIX/rINNER/rNF want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rM64, 8); memcpy(&af_w, &af_rc_cl.v.f_rM64, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rM64 path=cross:RET/rMIX/rM64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMD, 8); memcpy(&af_w, &af_rc_cl.v.f_rMD, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rMD path=cross:RET/rMIX/rMD want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMA[0], 2); memcpy(&af_w, &af_rc_cl.v.f_rMA[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rMAE[0] path=cross:RET/rMIX/rMA[0]/rMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMA[1], 2); memcpy(&af_w, &af_rc_cl.v.f_rMA[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rMAE[1] path=cross:RET/rMIX/rMA[1]/rMAE want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_rMB, 1); memcpy(&af_w, &af_rc_cl.v.f_rMB, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=rMB path=cross:RET/rMIX/rMB want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
