/* AUTO-GENERATED two-direction oracle worker for case r2026-023. */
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

static ffi_type *af_ffi_S5_el[] = {
    &ffi_type_uint16,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S5 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S5_el };

static ffi_type *af_ffi_S10_el[] = {
    &af_ffi_S5,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S10 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S10_el };

static ffi_type *af_ffi_S17_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S17 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S17_el };

static ffi_type *af_ffi_S22_el[] = {
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S22 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S22_el };

static ffi_type *af_ffi_S30_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S30 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S30_el };

static ffi_type *af_ffi_S33_el[] = {
    &af_ffi_S30,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S33 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S33_el };

static ffi_type *af_ffi_S43_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint64,
    &ffi_type_sint8,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S43 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S43_el };

static ffi_type *af_ffi_S45_el[] = {
    &ffi_type_uint64,
    &af_ffi_S43,
    NULL
};
static ffi_type af_ffi_S45 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S45_el };

static ffi_type *af_ffi_S56_el[] = {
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
static ffi_type af_ffi_S56 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S56_el };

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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S45, af_off);
        printf("FL S45 %zu %u\n", (size_t)af_ffi_S45.size, (unsigned)af_ffi_S45.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S45.elements[af_i] != NULL) {
                printf("FO S45 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S45 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S43, af_off);
        printf("FL S43 %zu %u\n", (size_t)af_ffi_S43.size, (unsigned)af_ffi_S43.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S43.elements[af_i] != NULL) {
                printf("FO S43 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S43 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S56, af_off);
        printf("FL S56 %zu %u\n", (size_t)af_ffi_S56.size, (unsigned)af_ffi_S56.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S56.elements[af_i] != NULL) {
                printf("FO S56 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S56 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    af_R_t af_r;
    af_r.f_A47[0] = (uint64_t)((p_P2.f_L9) + (p_P3.f_A14[1]));
    af_r.f_A47[1] = (uint64_t)((p_P6.f_A44[0].f_A42[0]) + (p_P3.f_L12));
    af_r.f_A47[2] = (uint64_t)(p_P5.f_A31[0].f_A24[2]);
    af_r.f_A47[3] = (uint64_t)(p_P5.f_A31[0].f_A28[0]);
    af_r.f_A49[0] = (double)((p_P5.f_A31[0].f_A28[2]) + (3));
    af_r.f_A49[1] = (double)(p_P6.f_L34);
    af_r.f_L50 = (uint64_t)(p_P6.f_A44[0].f_L40);
    af_r.f_L51 = (double)((p_P2.f_L9) + (2));
    af_r.f_A53[0] = (float)(p_P3.f_L16);
    af_r.f_A53[1] = (float)((p_P6.f_A44[0].f_A39[0]) + (p_P5.f_A31[0].f_A28[1]));
    af_r.f_A55[0] = (int32_t)((p_P4.f_A20[0]) + (1));
    af_r.f_A55[1] = (int32_t)(p_P5.f_A31[0].f_A28[1]);
    af_r.f_A55[2] = (int32_t)(p_P2.f_S5.f_L2);
    af_r.f_A55[3] = (int32_t)((p_P4.f_L21) + (p_P5.f_A31[0].f_A28[0]));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst), &af_b, 1); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S5.f_L2, &af_b, 2); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S5.f_A4[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L6, &af_b, 8); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_L7, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L8, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L9, &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_L11, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_L12, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A14[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_A14[1], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A14[2], &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_L15, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_L16, &af_b, 1); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_L18, &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_A20[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_A20[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000c0000000ULL; memcpy(&(*dst).f_A20[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_L21, &af_b, 1); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_A31[0].f_A24[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_A31[0].f_A24[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_A31[0].f_A24[2], &af_b, 4); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A31[0].f_L25, &af_b, 1); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_A31[0].f_L26, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A31[0].f_A28[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_A31[0].f_A28[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000041800000ULL; memcpy(&(*dst).f_A31[0].f_A28[2], &af_b, 4); }
    { uint64_t af_b = 0x4028400000000000ULL; memcpy(&(*dst).f_A31[0].f_L29, &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_L32, &af_b, 8); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_L34, &af_b, 8); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A44[0].f_L35, &af_b, 4); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A44[0].f_A37[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A44[0].f_A37[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_A44[0].f_A37[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A44[0].f_A37[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A44[0].f_A39[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A44[0].f_L40, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A44[0].f_A42[0], &af_b, 4); }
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
    printf("AFCASE r2026-023\n");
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
    af_argtypes[0] = &ffi_type_uint16;
    af_argtypes[1] = &ffi_type_sint8;
    af_argtypes[2] = &af_ffi_S10;
    af_argtypes[3] = &af_ffi_S17;
    af_argtypes[4] = &af_ffi_S22;
    af_argtypes[5] = &af_ffi_S33;
    af_argtypes[6] = &af_ffi_S45;
    af_argtypes[7] = NULL;
    ffi_type *af_rtype = &af_ffi_S56;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A47[0], 8); memcpy(&af_w, &af_exp.f_A47[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L46[0] path=RET/S56/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A47[1], 8); memcpy(&af_w, &af_exp.f_A47[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L46[1] path=RET/S56/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A47[2], 8); memcpy(&af_w, &af_exp.f_A47[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L46[2] path=RET/S56/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A47[3], 8); memcpy(&af_w, &af_exp.f_A47[3], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L46[3] path=RET/S56/A47[3]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A49[0], 8); memcpy(&af_w, &af_exp.f_A49[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L48[0] path=RET/S56/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A49[1], 8); memcpy(&af_w, &af_exp.f_A49[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L48[1] path=RET/S56/A49[1]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L50, 8); memcpy(&af_w, &af_exp.f_L50, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L50 path=RET/S56/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L51, 8); memcpy(&af_w, &af_exp.f_L51, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L51 path=RET/S56/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A53[0], 4); memcpy(&af_w, &af_exp.f_A53[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L52[0] path=RET/S56/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A53[1], 4); memcpy(&af_w, &af_exp.f_A53[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L52[1] path=RET/S56/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A55[0], 4); memcpy(&af_w, &af_exp.f_A55[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L54[0] path=RET/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A55[1], 4); memcpy(&af_w, &af_exp.f_A55[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L54[1] path=RET/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A55[2], 4); memcpy(&af_w, &af_exp.f_A55[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L54[2] path=RET/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A55[3], 4); memcpy(&af_w, &af_exp.f_A55[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L54[3] path=RET/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 2); memcpy(&af_w, &af_wc_P0.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 1); memcpy(&af_w, &af_wc_P1.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S5.f_L2, 2); memcpy(&af_w, &af_wc_P2.v.f_S5.f_L2, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=P2/S10/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S5.f_A4[0], 1); memcpy(&af_w, &af_wc_P2.v.f_S5.f_A4[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0] path=P2/S10/S5/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L6, 8); memcpy(&af_w, &af_wc_P2.v.f_L6, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=P2/S10/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L7, 4); memcpy(&af_w, &af_wc_P2.v.f_L7, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P2/S10/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L8, 4); memcpy(&af_w, &af_wc_P2.v.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P2/S10/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L9, 8); memcpy(&af_w, &af_wc_P2.v.f_L9, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=P2/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L11, 8); memcpy(&af_w, &af_wc_P3.v.f_L11, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P3/S17/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L12, 8); memcpy(&af_w, &af_wc_P3.v.f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=P3/S17/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A14[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=P3/S17/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A14[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[1] path=P3/S17/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2], 4); memcpy(&af_w, &af_wc_P3.v.f_A14[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[2] path=P3/S17/A14[2]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L15, 4); memcpy(&af_w, &af_wc_P3.v.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=P3/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L16, 1); memcpy(&af_w, &af_wc_P3.v.f_L16, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P3/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L18, 4); memcpy(&af_w, &af_wc_P4.v.f_L18, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=P4/S22/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A20[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A20[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=P4/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A20[1], 4); memcpy(&af_w, &af_wc_P4.v.f_A20[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=P4/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A20[2], 4); memcpy(&af_w, &af_wc_P4.v.f_A20[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2] path=P4/S22/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L21, 1); memcpy(&af_w, &af_wc_P4.v.f_L21, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P4/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A24[0], 4); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_A24[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][0] path=P5/S33/A31[0]/S30/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A24[1], 4); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_A24[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][1] path=P5/S33/A31[0]/S30/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A24[2], 4); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_A24[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][2] path=P5/S33/A31[0]/S30/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_L25, 1); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_L25, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[0] path=P5/S33/A31[0]/S30/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_L26, 4); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_L26, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=P5/S33/A31[0]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A28[0], 4); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_A28[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0][0] path=P5/S33/A31[0]/S30/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A28[1], 4); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_A28[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0][1] path=P5/S33/A31[0]/S30/A28[1]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A28[2], 4); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_A28[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0][2] path=P5/S33/A31[0]/S30/A28[2]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_L29, 8); memcpy(&af_w, &af_wc_P5.v.f_A31[0].f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0] path=P5/S33/A31[0]/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L32, 8); memcpy(&af_w, &af_wc_P5.v.f_L32, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P5/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L34, 8); memcpy(&af_w, &af_wc_P6.v.f_L34, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=P6/S45/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_L35, 4); memcpy(&af_w, &af_wc_P6.v.f_A44[0].f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[0] path=P6/S45/A44[0]/S43/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A37[0], 1); memcpy(&af_w, &af_wc_P6.v.f_A44[0].f_A37[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][0] path=P6/S45/A44[0]/S43/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A37[1], 1); memcpy(&af_w, &af_wc_P6.v.f_A44[0].f_A37[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][1] path=P6/S45/A44[0]/S43/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A37[2], 1); memcpy(&af_w, &af_wc_P6.v.f_A44[0].f_A37[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][2] path=P6/S45/A44[0]/S43/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A37[3], 1); memcpy(&af_w, &af_wc_P6.v.f_A44[0].f_A37[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][3] path=P6/S45/A44[0]/S43/A37[3]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A39[0], 8); memcpy(&af_w, &af_wc_P6.v.f_A44[0].f_A39[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[0][0] path=P6/S45/A44[0]/S43/A39[0]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_L40, 1); memcpy(&af_w, &af_wc_P6.v.f_A44[0].f_L40, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=P6/S45/A44[0]/S43/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A42[0], 4); memcpy(&af_w, &af_wc_P6.v.f_A44[0].f_A42[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[0][0] path=P6/S45/A44[0]/S43/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 2); memcpy(&af_w, &af_wp_P0.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 1); memcpy(&af_w, &af_wp_P1.v, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S5.f_L2, 2); memcpy(&af_w, &af_wp_P2.v.f_S5.f_L2, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2 path=preserve:P2/S10/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S5.f_A4[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S5.f_A4[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3[0] path=preserve:P2/S10/S5/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L6, 8); memcpy(&af_w, &af_wp_P2.v.f_L6, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6 path=preserve:P2/S10/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L7, 4); memcpy(&af_w, &af_wp_P2.v.f_L7, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P2/S10/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L8, 4); memcpy(&af_w, &af_wp_P2.v.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P2/S10/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L9, 8); memcpy(&af_w, &af_wp_P2.v.f_L9, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=preserve:P2/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L11, 8); memcpy(&af_w, &af_wp_P3.v.f_L11, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P3/S17/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L12, 8); memcpy(&af_w, &af_wp_P3.v.f_L12, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=preserve:P3/S17/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A14[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[0] path=preserve:P3/S17/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A14[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[1] path=preserve:P3/S17/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A14[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A14[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13[2] path=preserve:P3/S17/A14[2]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L15, 4); memcpy(&af_w, &af_wp_P3.v.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=preserve:P3/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L16, 1); memcpy(&af_w, &af_wp_P3.v.f_L16, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P3/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L18, 4); memcpy(&af_w, &af_wp_P4.v.f_L18, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18 path=preserve:P4/S22/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A20[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A20[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=preserve:P4/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A20[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A20[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=preserve:P4/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A20[2], 4); memcpy(&af_w, &af_wp_P4.v.f_A20[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2] path=preserve:P4/S22/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L21, 1); memcpy(&af_w, &af_wp_P4.v.f_L21, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P4/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_A24[0], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A24[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][0] path=preserve:P5/S33/A31[0]/S30/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_A24[1], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A24[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][1] path=preserve:P5/S33/A31[0]/S30/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_A24[2], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A24[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][2] path=preserve:P5/S33/A31[0]/S30/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_L25, 1); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_L25, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[0] path=preserve:P5/S33/A31[0]/S30/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_L26, 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_L26, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=preserve:P5/S33/A31[0]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_A28[0], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A28[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0][0] path=preserve:P5/S33/A31[0]/S30/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_A28[1], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A28[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0][1] path=preserve:P5/S33/A31[0]/S30/A28[1]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_A28[2], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A28[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27[0][2] path=preserve:P5/S33/A31[0]/S30/A28[2]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A31[0].f_L29, 8); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29[0] path=preserve:P5/S33/A31[0]/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L32, 8); memcpy(&af_w, &af_wp_P5.v.f_L32, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P5/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L34, 8); memcpy(&af_w, &af_wp_P6.v.f_L34, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=preserve:P6/S45/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A44[0].f_L35, 4); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_L35, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35[0] path=preserve:P6/S45/A44[0]/S43/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A44[0].f_A37[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A37[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][0] path=preserve:P6/S45/A44[0]/S43/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A44[0].f_A37[1], 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A37[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][1] path=preserve:P6/S45/A44[0]/S43/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A44[0].f_A37[2], 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A37[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][2] path=preserve:P6/S45/A44[0]/S43/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A44[0].f_A37[3], 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A37[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0][3] path=preserve:P6/S45/A44[0]/S43/A37[3]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A44[0].f_A39[0], 8); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A39[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38[0][0] path=preserve:P6/S45/A44[0]/S43/A39[0]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A44[0].f_L40, 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_L40, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=preserve:P6/S45/A44[0]/S43/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A44[0].f_A42[0], 4); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A42[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[0][0] path=preserve:P6/S45/A44[0]/S43/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A47[0], 8); memcpy(&af_w, &af_exp.f_A47[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L46[0] path=RET/S56/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A47[1], 8); memcpy(&af_w, &af_exp.f_A47[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L46[1] path=RET/S56/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A47[2], 8); memcpy(&af_w, &af_exp.f_A47[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L46[2] path=RET/S56/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A47[3], 8); memcpy(&af_w, &af_exp.f_A47[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L46[3] path=RET/S56/A47[3]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A49[0], 8); memcpy(&af_w, &af_exp.f_A49[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L48[0] path=RET/S56/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A49[1], 8); memcpy(&af_w, &af_exp.f_A49[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L48[1] path=RET/S56/A49[1]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L50, 8); memcpy(&af_w, &af_exp.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L50 path=RET/S56/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L51, 8); memcpy(&af_w, &af_exp.f_L51, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L51 path=RET/S56/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A53[0], 4); memcpy(&af_w, &af_exp.f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L52[0] path=RET/S56/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A53[1], 4); memcpy(&af_w, &af_exp.f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L52[1] path=RET/S56/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[0], 4); memcpy(&af_w, &af_exp.f_A55[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L54[0] path=RET/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[1], 4); memcpy(&af_w, &af_exp.f_A55[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L54[1] path=RET/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[2], 4); memcpy(&af_w, &af_exp.f_A55[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L54[2] path=RET/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[3], 4); memcpy(&af_w, &af_exp.f_A55[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L54[3] path=RET/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 2); memcpy(&af_w, &af_wl_P0.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 1); memcpy(&af_w, &af_wl_P1.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S5.f_L2, 2); memcpy(&af_w, &af_wl_P2.v.f_S5.f_L2, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=P2/S10/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S5.f_A4[0], 1); memcpy(&af_w, &af_wl_P2.v.f_S5.f_A4[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0] path=P2/S10/S5/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L6, 8); memcpy(&af_w, &af_wl_P2.v.f_L6, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=P2/S10/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L7, 4); memcpy(&af_w, &af_wl_P2.v.f_L7, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P2/S10/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L8, 4); memcpy(&af_w, &af_wl_P2.v.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P2/S10/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L9, 8); memcpy(&af_w, &af_wl_P2.v.f_L9, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=P2/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L11, 8); memcpy(&af_w, &af_wl_P3.v.f_L11, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P3/S17/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L12, 8); memcpy(&af_w, &af_wl_P3.v.f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=P3/S17/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A14[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=P3/S17/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A14[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[1] path=P3/S17/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A14[2], 4); memcpy(&af_w, &af_wl_P3.v.f_A14[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[2] path=P3/S17/A14[2]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L15, 4); memcpy(&af_w, &af_wl_P3.v.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=P3/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L16, 1); memcpy(&af_w, &af_wl_P3.v.f_L16, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P3/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L18, 4); memcpy(&af_w, &af_wl_P4.v.f_L18, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=P4/S22/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A20[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A20[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=P4/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A20[1], 4); memcpy(&af_w, &af_wl_P4.v.f_A20[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=P4/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A20[2], 4); memcpy(&af_w, &af_wl_P4.v.f_A20[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2] path=P4/S22/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L21, 1); memcpy(&af_w, &af_wl_P4.v.f_L21, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P4/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A24[0], 4); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_A24[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][0] path=P5/S33/A31[0]/S30/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A24[1], 4); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_A24[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][1] path=P5/S33/A31[0]/S30/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A24[2], 4); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_A24[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][2] path=P5/S33/A31[0]/S30/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_L25, 1); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_L25, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[0] path=P5/S33/A31[0]/S30/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_L26, 4); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_L26, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=P5/S33/A31[0]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A28[0], 4); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_A28[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0][0] path=P5/S33/A31[0]/S30/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A28[1], 4); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_A28[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0][1] path=P5/S33/A31[0]/S30/A28[1]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_A28[2], 4); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_A28[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0][2] path=P5/S33/A31[0]/S30/A28[2]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A31[0].f_L29, 8); memcpy(&af_w, &af_wl_P5.v.f_A31[0].f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0] path=P5/S33/A31[0]/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L32, 8); memcpy(&af_w, &af_wl_P5.v.f_L32, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P5/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L34, 8); memcpy(&af_w, &af_wl_P6.v.f_L34, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=P6/S45/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_L35, 4); memcpy(&af_w, &af_wl_P6.v.f_A44[0].f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[0] path=P6/S45/A44[0]/S43/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A37[0], 1); memcpy(&af_w, &af_wl_P6.v.f_A44[0].f_A37[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][0] path=P6/S45/A44[0]/S43/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A37[1], 1); memcpy(&af_w, &af_wl_P6.v.f_A44[0].f_A37[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][1] path=P6/S45/A44[0]/S43/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A37[2], 1); memcpy(&af_w, &af_wl_P6.v.f_A44[0].f_A37[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][2] path=P6/S45/A44[0]/S43/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A37[3], 1); memcpy(&af_w, &af_wl_P6.v.f_A44[0].f_A37[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][3] path=P6/S45/A44[0]/S43/A37[3]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A39[0], 8); memcpy(&af_w, &af_wl_P6.v.f_A44[0].f_A39[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[0][0] path=P6/S45/A44[0]/S43/A39[0]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_L40, 1); memcpy(&af_w, &af_wl_P6.v.f_A44[0].f_L40, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=P6/S45/A44[0]/S43/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A44[0].f_A42[0], 4); memcpy(&af_w, &af_wl_P6.v.f_A44[0].f_A42[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[0][0] path=P6/S45/A44[0]/S43/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 2); memcpy(&af_w, &af_wp_P0.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 1); memcpy(&af_w, &af_wp_P1.v, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S5.f_L2, 2); memcpy(&af_w, &af_wp_P2.v.f_S5.f_L2, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2 path=preserve-closure:P2/S10/S5/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S5.f_A4[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S5.f_A4[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3[0] path=preserve-closure:P2/S10/S5/A4[0]/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L6, 8); memcpy(&af_w, &af_wp_P2.v.f_L6, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6 path=preserve-closure:P2/S10/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L7, 4); memcpy(&af_w, &af_wp_P2.v.f_L7, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P2/S10/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L8, 4); memcpy(&af_w, &af_wp_P2.v.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P2/S10/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L9, 8); memcpy(&af_w, &af_wp_P2.v.f_L9, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=preserve-closure:P2/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L11, 8); memcpy(&af_w, &af_wp_P3.v.f_L11, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P3/S17/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L12, 8); memcpy(&af_w, &af_wp_P3.v.f_L12, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=preserve-closure:P3/S17/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A14[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[0] path=preserve-closure:P3/S17/A14[0]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A14[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[1] path=preserve-closure:P3/S17/A14[1]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A14[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A14[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13[2] path=preserve-closure:P3/S17/A14[2]/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L15, 4); memcpy(&af_w, &af_wp_P3.v.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=preserve-closure:P3/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L16, 1); memcpy(&af_w, &af_wp_P3.v.f_L16, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P3/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L18, 4); memcpy(&af_w, &af_wp_P4.v.f_L18, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18 path=preserve-closure:P4/S22/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A20[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A20[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=preserve-closure:P4/S22/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A20[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A20[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=preserve-closure:P4/S22/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A20[2], 4); memcpy(&af_w, &af_wp_P4.v.f_A20[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2] path=preserve-closure:P4/S22/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L21, 1); memcpy(&af_w, &af_wp_P4.v.f_L21, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P4/S22/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_A24[0], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A24[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][0] path=preserve-closure:P5/S33/A31[0]/S30/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_A24[1], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A24[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][1] path=preserve-closure:P5/S33/A31[0]/S30/A24[1]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_A24[2], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A24[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][2] path=preserve-closure:P5/S33/A31[0]/S30/A24[2]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_L25, 1); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_L25, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[0] path=preserve-closure:P5/S33/A31[0]/S30/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_L26, 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_L26, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=preserve-closure:P5/S33/A31[0]/S30/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_A28[0], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A28[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0][0] path=preserve-closure:P5/S33/A31[0]/S30/A28[0]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_A28[1], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A28[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0][1] path=preserve-closure:P5/S33/A31[0]/S30/A28[1]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_A28[2], 4); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_A28[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27[0][2] path=preserve-closure:P5/S33/A31[0]/S30/A28[2]/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A31[0].f_L29, 8); memcpy(&af_w, &af_wp_P5.v.f_A31[0].f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29[0] path=preserve-closure:P5/S33/A31[0]/S30/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L32, 8); memcpy(&af_w, &af_wp_P5.v.f_L32, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P5/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L34, 8); memcpy(&af_w, &af_wp_P6.v.f_L34, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=preserve-closure:P6/S45/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A44[0].f_L35, 4); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_L35, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35[0] path=preserve-closure:P6/S45/A44[0]/S43/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A44[0].f_A37[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A37[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][0] path=preserve-closure:P6/S45/A44[0]/S43/A37[0]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A44[0].f_A37[1], 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A37[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][1] path=preserve-closure:P6/S45/A44[0]/S43/A37[1]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A44[0].f_A37[2], 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A37[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][2] path=preserve-closure:P6/S45/A44[0]/S43/A37[2]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A44[0].f_A37[3], 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A37[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0][3] path=preserve-closure:P6/S45/A44[0]/S43/A37[3]/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A44[0].f_A39[0], 8); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A39[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38[0][0] path=preserve-closure:P6/S45/A44[0]/S43/A39[0]/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A44[0].f_L40, 1); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_L40, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=preserve-closure:P6/S45/A44[0]/S43/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A44[0].f_A42[0], 4); memcpy(&af_w, &af_wp_P6.v.f_A44[0].f_A42[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[0][0] path=preserve-closure:P6/S45/A44[0]/S43/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A47[0], 8); memcpy(&af_w, &af_exp.f_A47[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L46[0] path=RET/S56/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A47[1], 8); memcpy(&af_w, &af_exp.f_A47[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L46[1] path=RET/S56/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A47[2], 8); memcpy(&af_w, &af_exp.f_A47[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L46[2] path=RET/S56/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A47[3], 8); memcpy(&af_w, &af_exp.f_A47[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L46[3] path=RET/S56/A47[3]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A49[0], 8); memcpy(&af_w, &af_exp.f_A49[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L48[0] path=RET/S56/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A49[1], 8); memcpy(&af_w, &af_exp.f_A49[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L48[1] path=RET/S56/A49[1]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L50, 8); memcpy(&af_w, &af_exp.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L50 path=RET/S56/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L51, 8); memcpy(&af_w, &af_exp.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L51 path=RET/S56/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A53[0], 4); memcpy(&af_w, &af_exp.f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L52[0] path=RET/S56/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A53[1], 4); memcpy(&af_w, &af_exp.f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L52[1] path=RET/S56/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A55[0], 4); memcpy(&af_w, &af_exp.f_A55[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L54[0] path=RET/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A55[1], 4); memcpy(&af_w, &af_exp.f_A55[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L54[1] path=RET/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A55[2], 4); memcpy(&af_w, &af_exp.f_A55[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L54[2] path=RET/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A55[3], 4); memcpy(&af_w, &af_exp.f_A55[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L54[3] path=RET/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A47[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A47[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L46[0] path=cross:RET/S56/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A47[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A47[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L46[1] path=cross:RET/S56/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A47[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A47[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L46[2] path=cross:RET/S56/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A47[3], 8); memcpy(&af_w, &af_rc_cl.v.f_A47[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L46[3] path=cross:RET/S56/A47[3]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A49[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A49[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L48[0] path=cross:RET/S56/A49[0]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A49[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A49[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L48[1] path=cross:RET/S56/A49[1]/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L50, 8); memcpy(&af_w, &af_rc_cl.v.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L50 path=cross:RET/S56/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L51, 8); memcpy(&af_w, &af_rc_cl.v.f_L51, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L51 path=cross:RET/S56/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A53[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L52[0] path=cross:RET/S56/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A53[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L52[1] path=cross:RET/S56/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A55[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L54[0] path=cross:RET/S56/A55[0]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A55[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L54[1] path=cross:RET/S56/A55[1]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A55[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L54[2] path=cross:RET/S56/A55[2]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A55[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A55[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L54[3] path=cross:RET/S56/A55[3]/L54 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
