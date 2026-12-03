/* AUTO-GENERATED two-direction oracle worker for case r777-020. */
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

static ffi_type *af_ffi_S5_el[] = {
    &ffi_type_uint64,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S5 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S5_el };

static ffi_type *af_ffi_S10_el[] = {
    &af_ffi_S5,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S10 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S10_el };

static ffi_type *af_ffi_S11_el[] = {
    &ffi_type_double,
    &af_ffi_S10,
    NULL
};
static ffi_type af_ffi_S11 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S11_el };

static ffi_type *af_ffi_S17_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S17 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S17_el };

static ffi_type *af_ffi_S18_el[] = {
    &ffi_type_uint64,
    &ffi_type_double,
    &af_ffi_S17,
    NULL
};
static ffi_type af_ffi_S18 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S18_el };

static void af_emit_ffi_layout(void) {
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

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2) {
    af_R_t af_r;
    af_r = (int8_t)((p_P0.f_L0) + (3));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_L0, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S10.f_S5.f_L1, &af_b, 8); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S10.f_S5.f_L2, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S10.f_S5.f_L3, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S10.f_S5.f_L4, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S10.f_A7[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S10.f_A7[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S10.f_A9[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S10.f_A9[1], &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_L13, &af_b, 8); }
    { uint64_t af_b = 0x4090000000000000ULL; memcpy(&(*dst).f_L14, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S17.f_L15, &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S17.f_L16, &af_b, 2); }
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
    printf("AFCASE r777-020\n");
    af_native_dump_layout(stdout);
    af_emit_ffi_layout();

    struct af_w_P0 { uint64_t g0; af_arg_P0_t v; uint64_t g1; };
    static struct af_w_P0 af_wc_P0, af_wl_P0, af_wp_P0;
    struct af_w_P1 { uint64_t g0; af_arg_P1_t v; uint64_t g1; };
    static struct af_w_P1 af_wc_P1, af_wl_P1, af_wp_P1;
    struct af_w_P2 { uint64_t g0; af_arg_P2_t v; uint64_t g1; };
    static struct af_w_P2 af_wc_P2, af_wl_P2, af_wp_P2;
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
    af_wc_P0.g0 = af_guard_magic("arg:P0:call:g0"); af_wc_P0.g1 = af_guard_magic("arg:P0:call:g1");
    af_wl_P0.g0 = af_guard_magic("arg:P0:closure:g0"); af_wl_P0.g1 = af_guard_magic("arg:P0:closure:g1");
    af_wp_P0.g0 = af_guard_magic("arg:P0:pristine:g0"); af_wp_P0.g1 = af_guard_magic("arg:P0:pristine:g1");
    af_wc_P1.g0 = af_guard_magic("arg:P1:call:g0"); af_wc_P1.g1 = af_guard_magic("arg:P1:call:g1");
    af_wl_P1.g0 = af_guard_magic("arg:P1:closure:g0"); af_wl_P1.g1 = af_guard_magic("arg:P1:closure:g1");
    af_wp_P1.g0 = af_guard_magic("arg:P1:pristine:g0"); af_wp_P1.g1 = af_guard_magic("arg:P1:pristine:g1");
    af_wc_P2.g0 = af_guard_magic("arg:P2:call:g0"); af_wc_P2.g1 = af_guard_magic("arg:P2:call:g1");
    af_wl_P2.g0 = af_guard_magic("arg:P2:closure:g0"); af_wl_P2.g1 = af_guard_magic("arg:P2:closure:g1");
    af_wp_P2.g0 = af_guard_magic("arg:P2:pristine:g0"); af_wp_P2.g1 = af_guard_magic("arg:P2:pristine:g1");
    af_rs_call.g0 = af_guard_magic("ret:call:g0"); af_rs_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_S11;
    af_argtypes[1] = &ffi_type_sint32;
    af_argtypes[2] = &af_ffi_S18;
    af_argtypes[3] = NULL;
    ffi_type *af_rtype = &ffi_type_sint8;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 3, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_vals[2] = &af_wc_P2.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir, 1); memcpy(&af_w, &af_exp, 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L19 path=RET/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    af_check_guard(af_wp_P0.g0, af_guard_magic("arg:P0:pristine:g0"), "direct", "arg:P0:pristine:g0", &n_direct);
    af_check_guard(af_wp_P0.g1, af_guard_magic("arg:P0:pristine:g1"), "direct", "arg:P0:pristine:g1", &n_direct);
    af_check_guard(af_wp_P1.g0, af_guard_magic("arg:P1:pristine:g0"), "direct", "arg:P1:pristine:g0", &n_direct);
    af_check_guard(af_wp_P1.g1, af_guard_magic("arg:P1:pristine:g1"), "direct", "arg:P1:pristine:g1", &n_direct);
    af_check_guard(af_wp_P2.g0, af_guard_magic("arg:P2:pristine:g0"), "direct", "arg:P2:pristine:g0", &n_direct);
    af_check_guard(af_wp_P2.g1, af_guard_magic("arg:P2:pristine:g1"), "direct", "arg:P2:pristine:g1", &n_direct);
    ffi_call(&af_cif, FFI_FN(af_native_fn), &af_rs_call.slot, af_vals);
    af_check_guard(af_wc_P0.g0, af_guard_magic("arg:P0:call:g0"), "call", "arg:P0:call:g0", &n_call);
    af_check_guard(af_wc_P0.g1, af_guard_magic("arg:P0:call:g1"), "call", "arg:P0:call:g1", &n_call);
    af_check_guard(af_wc_P1.g0, af_guard_magic("arg:P1:call:g0"), "call", "arg:P1:call:g0", &n_call);
    af_check_guard(af_wc_P1.g1, af_guard_magic("arg:P1:call:g1"), "call", "arg:P1:call:g1", &n_call);
    af_check_guard(af_wc_P2.g0, af_guard_magic("arg:P2:call:g0"), "call", "arg:P2:call:g0", &n_call);
    af_check_guard(af_wc_P2.g1, af_guard_magic("arg:P2:call:g1"), "call", "arg:P2:call:g1", &n_call);
    af_check_guard(af_rs_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rs_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 8); memcpy(&af_w, &af_wc_P0.v.f_L0, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S11/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_S5.f_L1, 8); memcpy(&af_w, &af_wc_P0.v.f_S10.f_S5.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P0/S11/S10/S5/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_S5.f_L2, 4); memcpy(&af_w, &af_wc_P0.v.f_S10.f_S5.f_L2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P0/S11/S10/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_S5.f_L3, 2); memcpy(&af_w, &af_wc_P0.v.f_S10.f_S5.f_L3, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P0/S11/S10/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_S5.f_L4, 1); memcpy(&af_w, &af_wc_P0.v.f_S10.f_S5.f_L4, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P0/S11/S10/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_A7[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S10.f_A7[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=P0/S11/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_A7[1], 4); memcpy(&af_w, &af_wc_P0.v.f_S10.f_A7[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=P0/S11/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_A9[0], 8); memcpy(&af_w, &af_wc_P0.v.f_S10.f_A9[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0] path=P0/S11/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_A9[1], 8); memcpy(&af_w, &af_wc_P0.v.f_S10.f_A9[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[1] path=P0/S11/S10/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 4); memcpy(&af_w, &af_wc_P1.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=P1/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L13, 8); memcpy(&af_w, &af_wc_P2.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P2/S18/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L14, 8); memcpy(&af_w, &af_wc_P2.v.f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P2/S18/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S17.f_L15, 2); memcpy(&af_w, &af_wc_P2.v.f_S17.f_L15, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=P2/S18/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S17.f_L16, 2); memcpy(&af_w, &af_wc_P2.v.f_S17.f_L16, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P2/S18/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L0, 8); memcpy(&af_w, &af_wp_P0.v.f_L0, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S11/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S10.f_S5.f_L1, 8); memcpy(&af_w, &af_wp_P0.v.f_S10.f_S5.f_L1, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P0/S11/S10/S5/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S10.f_S5.f_L2, 4); memcpy(&af_w, &af_wp_P0.v.f_S10.f_S5.f_L2, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P0/S11/S10/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S10.f_S5.f_L3, 2); memcpy(&af_w, &af_wp_P0.v.f_S10.f_S5.f_L3, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P0/S11/S10/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S10.f_S5.f_L4, 1); memcpy(&af_w, &af_wp_P0.v.f_S10.f_S5.f_L4, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P0/S11/S10/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S10.f_A7[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S10.f_A7[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=preserve:P0/S11/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S10.f_A7[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S10.f_A7[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=preserve:P0/S11/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S10.f_A9[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S10.f_A9[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[0] path=preserve:P0/S11/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S10.f_A9[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S10.f_A9[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8[1] path=preserve:P0/S11/S10/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 4); memcpy(&af_w, &af_wp_P1.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=preserve:P1/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L13, 8); memcpy(&af_w, &af_wp_P2.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P2/S18/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L14, 8); memcpy(&af_w, &af_wp_P2.v.f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P2/S18/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S17.f_L15, 2); memcpy(&af_w, &af_wp_P2.v.f_S17.f_L15, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=preserve:P2/S18/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S17.f_L16, 2); memcpy(&af_w, &af_wp_P2.v.f_S17.f_L16, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P2/S18/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 1); memcpy(&af_w, &af_exp, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L19 path=RET/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L0, 8); memcpy(&af_w, &af_wl_P0.v.f_L0, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S11/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_S5.f_L1, 8); memcpy(&af_w, &af_wl_P0.v.f_S10.f_S5.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P0/S11/S10/S5/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_S5.f_L2, 4); memcpy(&af_w, &af_wl_P0.v.f_S10.f_S5.f_L2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P0/S11/S10/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_S5.f_L3, 2); memcpy(&af_w, &af_wl_P0.v.f_S10.f_S5.f_L3, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P0/S11/S10/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_S5.f_L4, 1); memcpy(&af_w, &af_wl_P0.v.f_S10.f_S5.f_L4, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P0/S11/S10/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_A7[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S10.f_A7[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=P0/S11/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_A7[1], 4); memcpy(&af_w, &af_wl_P0.v.f_S10.f_A7[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=P0/S11/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_A9[0], 8); memcpy(&af_w, &af_wl_P0.v.f_S10.f_A9[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0] path=P0/S11/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S10.f_A9[1], 8); memcpy(&af_w, &af_wl_P0.v.f_S10.f_A9[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[1] path=P0/S11/S10/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 4); memcpy(&af_w, &af_wl_P1.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=P1/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L13, 8); memcpy(&af_w, &af_wl_P2.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P2/S18/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L14, 8); memcpy(&af_w, &af_wl_P2.v.f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P2/S18/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S17.f_L15, 2); memcpy(&af_w, &af_wl_P2.v.f_S17.f_L15, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=P2/S18/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S17.f_L16, 2); memcpy(&af_w, &af_wl_P2.v.f_S17.f_L16, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P2/S18/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L0, 8); memcpy(&af_w, &af_wp_P0.v.f_L0, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S11/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S10.f_S5.f_L1, 8); memcpy(&af_w, &af_wp_P0.v.f_S10.f_S5.f_L1, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P0/S11/S10/S5/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S10.f_S5.f_L2, 4); memcpy(&af_w, &af_wp_P0.v.f_S10.f_S5.f_L2, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P0/S11/S10/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S10.f_S5.f_L3, 2); memcpy(&af_w, &af_wp_P0.v.f_S10.f_S5.f_L3, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P0/S11/S10/S5/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S10.f_S5.f_L4, 1); memcpy(&af_w, &af_wp_P0.v.f_S10.f_S5.f_L4, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P0/S11/S10/S5/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S10.f_A7[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S10.f_A7[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=preserve-closure:P0/S11/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S10.f_A7[1], 4); memcpy(&af_w, &af_wp_P0.v.f_S10.f_A7[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=preserve-closure:P0/S11/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S10.f_A9[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S10.f_A9[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[0] path=preserve-closure:P0/S11/S10/A9[0]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S10.f_A9[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S10.f_A9[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8[1] path=preserve-closure:P0/S11/S10/A9[1]/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 4); memcpy(&af_w, &af_wp_P1.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=preserve-closure:P1/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L13, 8); memcpy(&af_w, &af_wp_P2.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P2/S18/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L14, 8); memcpy(&af_w, &af_wp_P2.v.f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P2/S18/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S17.f_L15, 2); memcpy(&af_w, &af_wp_P2.v.f_S17.f_L15, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=preserve-closure:P2/S18/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S17.f_L16, 2); memcpy(&af_w, &af_wp_P2.v.f_S17.f_L16, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P2/S18/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v, 1); memcpy(&af_w, &af_exp, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L19 path=RET/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rs_call.slot, 1); memcpy(&af_w, &af_rc_cl.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L19 path=cross:RET/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
