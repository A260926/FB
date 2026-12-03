/* AUTO-GENERATED two-direction oracle worker for case r2026-012. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(void);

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
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_float,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S9 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S9_el };

static void af_emit_ffi_layout(void) {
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
}

static af_R_t af_expected(void) {
    af_R_t af_r;
    { uint64_t af_cb = 0x0000000000000003ULL; memcpy(&(af_r).f_A1[0], &af_cb, 1); }
    { uint64_t af_cb = 0x0000000000000008ULL; memcpy(&(af_r).f_A1[1], &af_cb, 1); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A3[0], &af_cb, 2); }
    { uint64_t af_cb = 0x0000000040000000ULL; memcpy(&(af_r).f_L4, &af_cb, 4); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A6[0], &af_cb, 2); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A6[1], &af_cb, 2); }
    { uint64_t af_cb = 0x0000000000000000ULL; memcpy(&(af_r).f_A6[2], &af_cb, 2); }
    { uint64_t af_cb = 0x0000000000000004ULL; memcpy(&(af_r).f_A8[0], &af_cb, 2); }
    return af_r;
}

static af_R_t af_direct_adapter(void) {
    return af_native_fn();
}

static void af_closure_cb(ffi_cif *cif, void *out, void **args, void *ctx) {
    (void)cif; (void)ctx;
    af_R_t af_r = af_direct_adapter();
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(void);
static af_R_t af_closure_adapter(void *code) {
    return ((af_closure_fn_t)code)();
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r2026-012\n");
    af_native_dump_layout(stdout);
    af_emit_ffi_layout();

    struct af_rc_w { uint64_t g0; af_R_t v; uint64_t g1; };
    static struct af_rc_w af_rc_call, af_rc_cl;
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = NULL;
    ffi_type *af_rtype = &af_ffi_S9;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 0, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_R_t af_exp = af_expected();
    af_R_t af_dir = af_direct_adapter();
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A1[0], 1); memcpy(&af_w, &af_exp.f_A1[0], 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L0[0] path=RET/S9/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A1[1], 1); memcpy(&af_w, &af_exp.f_A1[1], 1); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L0[1] path=RET/S9/A1[1]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A3[0], 2); memcpy(&af_w, &af_exp.f_A3[0], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L2[0] path=RET/S9/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L4, 4); memcpy(&af_w, &af_exp.f_L4, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L4 path=RET/S9/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A6[0], 2); memcpy(&af_w, &af_exp.f_A6[0], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L5[0] path=RET/S9/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A6[1], 2); memcpy(&af_w, &af_exp.f_A6[1], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L5[1] path=RET/S9/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A6[2], 2); memcpy(&af_w, &af_exp.f_A6[2], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L5[2] path=RET/S9/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A8[0], 2); memcpy(&af_w, &af_exp.f_A8[0], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L7[0] path=RET/S9/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    ffi_call(&af_cif, FFI_FN(af_native_fn), &af_rc_call.v, af_vals);
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A1[0], 1); memcpy(&af_w, &af_exp.f_A1[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L0[0] path=RET/S9/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A1[1], 1); memcpy(&af_w, &af_exp.f_A1[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L0[1] path=RET/S9/A1[1]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A3[0], 2); memcpy(&af_w, &af_exp.f_A3[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L2[0] path=RET/S9/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L4, 4); memcpy(&af_w, &af_exp.f_L4, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L4 path=RET/S9/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A6[0], 2); memcpy(&af_w, &af_exp.f_A6[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L5[0] path=RET/S9/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A6[1], 2); memcpy(&af_w, &af_exp.f_A6[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L5[1] path=RET/S9/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A6[2], 2); memcpy(&af_w, &af_exp.f_A6[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L5[2] path=RET/S9/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A8[0], 2); memcpy(&af_w, &af_exp.f_A8[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L7[0] path=RET/S9/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code);

    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A1[0], 1); memcpy(&af_w, &af_exp.f_A1[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L0[0] path=RET/S9/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A1[1], 1); memcpy(&af_w, &af_exp.f_A1[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L0[1] path=RET/S9/A1[1]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A3[0], 2); memcpy(&af_w, &af_exp.f_A3[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L2[0] path=RET/S9/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L4, 4); memcpy(&af_w, &af_exp.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L4 path=RET/S9/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A6[0], 2); memcpy(&af_w, &af_exp.f_A6[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L5[0] path=RET/S9/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A6[1], 2); memcpy(&af_w, &af_exp.f_A6[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L5[1] path=RET/S9/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A6[2], 2); memcpy(&af_w, &af_exp.f_A6[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L5[2] path=RET/S9/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A8[0], 2); memcpy(&af_w, &af_exp.f_A8[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L7[0] path=RET/S9/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A1[0], 1); memcpy(&af_w, &af_rc_cl.v.f_A1[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L0[0] path=cross:RET/S9/A1[0]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A1[1], 1); memcpy(&af_w, &af_rc_cl.v.f_A1[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L0[1] path=cross:RET/S9/A1[1]/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A3[0], 2); memcpy(&af_w, &af_rc_cl.v.f_A3[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L2[0] path=cross:RET/S9/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L4, 4); memcpy(&af_w, &af_rc_cl.v.f_L4, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L4 path=cross:RET/S9/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A6[0], 2); memcpy(&af_w, &af_rc_cl.v.f_A6[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L5[0] path=cross:RET/S9/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A6[1], 2); memcpy(&af_w, &af_rc_cl.v.f_A6[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L5[1] path=cross:RET/S9/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A6[2], 2); memcpy(&af_w, &af_rc_cl.v.f_A6[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L5[2] path=cross:RET/S9/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A8[0], 2); memcpy(&af_w, &af_rc_cl.v.f_A8[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L7[0] path=cross:RET/S9/A8[0]/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
