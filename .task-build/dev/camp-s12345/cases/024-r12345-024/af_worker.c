/* AUTO-GENERATED two-direction oracle worker for case r12345-024. */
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

static ffi_type *af_ffi_S4_el[] = {
    &ffi_type_uint16,
    &ffi_type_sint32,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S4 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S4_el };

static ffi_type *af_ffi_S14_el[] = {
    &ffi_type_sint32,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint16,
    &ffi_type_sint8,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S14 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S14_el };

static ffi_type *af_ffi_S15_el[] = {
    &af_ffi_S4,
    &ffi_type_sint8,
    &ffi_type_float,
    &af_ffi_S14,
    NULL
};
static ffi_type af_ffi_S15 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S15_el };

static ffi_type *af_ffi_S17_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S17 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S17_el };

static ffi_type *af_ffi_S24_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S24 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S24_el };

static ffi_type *af_ffi_S29_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &af_ffi_S24,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S29 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S29_el };

static ffi_type *af_ffi_S31_el[] = {
    &af_ffi_S17,
    &af_ffi_S17,
    &af_ffi_S17,
    &af_ffi_S17,
    &af_ffi_S29,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S31 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S31_el };

static ffi_type *af_ffi_S36_el[] = {
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_sint8,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S36 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S36_el };

static ffi_type *af_ffi_S41_el[] = {
    &ffi_type_double,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S41 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S41_el };

static ffi_type *af_ffi_S45_el[] = {
    &af_ffi_S41,
    &ffi_type_float,
    &ffi_type_uint64,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S45 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S45_el };

static ffi_type *af_ffi_S50_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S50 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S50_el };

static ffi_type *af_ffi_S57_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S57 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S57_el };

static ffi_type *af_ffi_S59_el[] = {
    &af_ffi_S45,
    &ffi_type_double,
    &af_ffi_S50,
    &af_ffi_S57,
    NULL
};
static ffi_type af_ffi_S59 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S59_el };

static ffi_type *af_ffi_S67_el[] = {
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S67 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S67_el };

static ffi_type *af_ffi_S70_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint64,
    &af_ffi_S67,
    &af_ffi_S67,
    &af_ffi_S67,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S70 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S70_el };

static ffi_type *af_ffi_S76_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S76 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S76_el };

static ffi_type *af_ffi_S81_el[] = {
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S81 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S81_el };

static ffi_type *af_ffi_S88_el[] = {
    &af_ffi_S81,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S88 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S88_el };

static ffi_type *af_ffi_S90_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &af_ffi_S88,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S90 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S90_el };

static ffi_type *af_ffi_S101_el[] = {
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
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S101 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S101_el };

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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S4, af_off);
        printf("FL S4 %zu %u\n", (size_t)af_ffi_S4.size, (unsigned)af_ffi_S4.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S4.elements[af_i] != NULL) {
                printf("FO S4 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S4 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S14, af_off);
        printf("FL S14 %zu %u\n", (size_t)af_ffi_S14.size, (unsigned)af_ffi_S14.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S14.elements[af_i] != NULL) {
                printf("FO S14 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S14 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S29, af_off);
        printf("FL S29 %zu %u\n", (size_t)af_ffi_S29.size, (unsigned)af_ffi_S29.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S29.elements[af_i] != NULL) {
                printf("FO S29 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S29 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S24, af_off);
        printf("FL S24 %zu %u\n", (size_t)af_ffi_S24.size, (unsigned)af_ffi_S24.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S24.elements[af_i] != NULL) {
                printf("FO S24 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S24 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S36, af_off);
        printf("FL S36 %zu %u\n", (size_t)af_ffi_S36.size, (unsigned)af_ffi_S36.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S36.elements[af_i] != NULL) {
                printf("FO S36 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S36 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S59, af_off);
        printf("FL S59 %zu %u\n", (size_t)af_ffi_S59.size, (unsigned)af_ffi_S59.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S59.elements[af_i] != NULL) {
                printf("FO S59 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S59 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S41, af_off);
        printf("FL S41 %zu %u\n", (size_t)af_ffi_S41.size, (unsigned)af_ffi_S41.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S41.elements[af_i] != NULL) {
                printf("FO S41 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S41 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S50, af_off);
        printf("FL S50 %zu %u\n", (size_t)af_ffi_S50.size, (unsigned)af_ffi_S50.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S50.elements[af_i] != NULL) {
                printf("FO S50 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S50 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S57, af_off);
        printf("FL S57 %zu %u\n", (size_t)af_ffi_S57.size, (unsigned)af_ffi_S57.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S57.elements[af_i] != NULL) {
                printf("FO S57 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S57 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S70, af_off);
        printf("FL S70 %zu %u\n", (size_t)af_ffi_S70.size, (unsigned)af_ffi_S70.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S70.elements[af_i] != NULL) {
                printf("FO S70 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S70 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S67, af_off);
        printf("FL S67 %zu %u\n", (size_t)af_ffi_S67.size, (unsigned)af_ffi_S67.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S67.elements[af_i] != NULL) {
                printf("FO S67 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S67 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S76, af_off);
        printf("FL S76 %zu %u\n", (size_t)af_ffi_S76.size, (unsigned)af_ffi_S76.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S76.elements[af_i] != NULL) {
                printf("FO S76 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S76 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S90, af_off);
        printf("FL S90 %zu %u\n", (size_t)af_ffi_S90.size, (unsigned)af_ffi_S90.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S90.elements[af_i] != NULL) {
                printf("FO S90 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S90 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S88, af_off);
        printf("FL S88 %zu %u\n", (size_t)af_ffi_S88.size, (unsigned)af_ffi_S88.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S88.elements[af_i] != NULL) {
                printf("FO S88 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S88 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S81, af_off);
        printf("FL S81 %zu %u\n", (size_t)af_ffi_S81.size, (unsigned)af_ffi_S81.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S81.elements[af_i] != NULL) {
                printf("FO S81 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S81 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S101, af_off);
        printf("FL S101 %zu %u\n", (size_t)af_ffi_S101.size, (unsigned)af_ffi_S101.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S101.elements[af_i] != NULL) {
                printf("FO S101 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S101 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6) {
    af_R_t af_r;
    af_r.f_A92[0] = (uint64_t)((p_P0.f_S14.f_L12) + (3));
    af_r.f_A92[1] = (uint64_t)(p_P3.f_S50.f_L48);
    af_r.f_A92[2] = (uint64_t)((p_P1.f_S29.f_S24.f_L21) + (p_P3.f_A58[0].f_A52[3]));
    af_r.f_A94[0] = (double)(p_P1.f_S29.f_A26[0]);
    af_r.f_A94[1] = (double)((p_P3.f_S45.f_L42) + (1));
    af_r.f_A94[2] = (double)(p_P6.f_A78[1]);
    af_r.f_L95 = (uint64_t)((p_P1.f_L30) + (p_P3.f_A58[0].f_A56[1]));
    af_r.f_L96 = (double)((p_P4.f_A68[0].f_A66[0]) + (p_P1.f_S29.f_A26[2]));
    af_r.f_A98[0] = (float)((p_P6.f_S88.f_A83[1]) + (2));
    af_r.f_A98[1] = (float)((p_P1.f_S29.f_A26[0]) + (3));
    af_r.f_A98[2] = (float)(p_P1.f_S29.f_S24.f_A23[1]);
    af_r.f_A100[0] = (int32_t)(p_P1.f_S29.f_A26[0]);
    af_r.f_A100[1] = (int32_t)(p_P0.f_S14.f_L12);
    af_r.f_A100[2] = (int32_t)(p_P3.f_A58[0].f_A56[0]);
    af_r.f_A100[3] = (int32_t)((p_P1.f_S29.f_A26[0]) + (1));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S4.f_L0, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S4.f_A2[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S4.f_L3, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A6[0], &af_b, 1); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_L7, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S14.f_L8, &af_b, 4); }
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_S14.f_A10[0], &af_b, 8); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_S14.f_A10[1], &af_b, 8); }
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_S14.f_A10[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S14.f_L11, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S14.f_L12, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S14.f_L13, &af_b, 2); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A18[0].f_L16, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A18[1].f_L16, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A18[2].f_L16, &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A18[3].f_L16, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S29.f_A20[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S29.f_A20[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S29.f_A20[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst).f_S29.f_A20[3], &af_b, 2); }
    { uint64_t af_b = 0x0000000040400000ULL; memcpy(&(*dst).f_S29.f_S24.f_L21, &af_b, 4); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_S29.f_S24.f_A23[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_S29.f_S24.f_A23[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S29.f_A26[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000040ULL; memcpy(&(*dst).f_S29.f_A26[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S29.f_A26[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S29.f_L27, &af_b, 2); }
    { uint64_t af_b = 0x4040000000000000ULL; memcpy(&(*dst).f_S29.f_L28, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L30, &af_b, 4); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L32, &af_b, 4); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_L33, &af_b, 4); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_L34, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L35, &af_b, 8); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x3fc0000000000000ULL; memcpy(&(*dst).f_S45.f_S41.f_L37, &af_b, 8); }
    { uint64_t af_b = 0x000000003e800000ULL; memcpy(&(*dst).f_S45.f_S41.f_L38, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S45.f_S41.f_A40[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S45.f_S41.f_A40[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_S45.f_L42, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S45.f_L43, &af_b, 8); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_S45.f_L44, &af_b, 4); }
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst).f_L46, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S50.f_L47, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_S50.f_L48, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S50.f_L49, &af_b, 2); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A58[0].f_A52[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_A58[0].f_A52[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A58[0].f_A52[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A58[0].f_A52[3], &af_b, 4); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_A58[0].f_A54[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A58[0].f_A54[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A58[0].f_A56[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A58[0].f_A56[1], &af_b, 2); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_L60, &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_L61, &af_b, 2); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_L62, &af_b, 8); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_A68[0].f_A64[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_A68[0].f_A64[1], &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_A68[0].f_A66[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000bf800000ULL; memcpy(&(*dst).f_A68[1].f_A64[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000044800000ULL; memcpy(&(*dst).f_A68[1].f_A64[1], &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_A68[1].f_A66[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_A68[2].f_A64[0], &af_b, 4); }
    { uint64_t af_b = 0x000000003fc00000ULL; memcpy(&(*dst).f_A68[2].f_A64[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000040000000ULL; memcpy(&(*dst).f_A68[2].f_A66[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L69, &af_b, 4); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_L71, &af_b, 8); }
    { uint64_t af_b = 0x4059000000000000ULL; memcpy(&(*dst).f_L72, &af_b, 8); }
    { uint64_t af_b = 0x403fa00000000000ULL; memcpy(&(*dst).f_A74[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L75, &af_b, 4); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A78[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A78[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_A78[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S88.f_S81.f_A80[0], &af_b, 4); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_S88.f_A83[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S88.f_A83[1], &af_b, 8); }
    { uint64_t af_b = 0x4070000000000000ULL; memcpy(&(*dst).f_S88.f_A83[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S88.f_L84, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S88.f_A86[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S88.f_L87, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L89, &af_b, 8); }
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
    printf("AFCASE r12345-024\n");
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
    af_argtypes[0] = &af_ffi_S15;
    af_argtypes[1] = &af_ffi_S31;
    af_argtypes[2] = &af_ffi_S36;
    af_argtypes[3] = &af_ffi_S59;
    af_argtypes[4] = &af_ffi_S70;
    af_argtypes[5] = &af_ffi_S76;
    af_argtypes[6] = &af_ffi_S90;
    af_argtypes[7] = NULL;
    ffi_type *af_rtype = &af_ffi_S101;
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A92[0], 8); memcpy(&af_w, &af_exp.f_A92[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L91[0] path=RET/S101/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A92[1], 8); memcpy(&af_w, &af_exp.f_A92[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L91[1] path=RET/S101/A92[1]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A92[2], 8); memcpy(&af_w, &af_exp.f_A92[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L91[2] path=RET/S101/A92[2]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A94[0], 8); memcpy(&af_w, &af_exp.f_A94[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L93[0] path=RET/S101/A94[0]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A94[1], 8); memcpy(&af_w, &af_exp.f_A94[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L93[1] path=RET/S101/A94[1]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A94[2], 8); memcpy(&af_w, &af_exp.f_A94[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L93[2] path=RET/S101/A94[2]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L95, 8); memcpy(&af_w, &af_exp.f_L95, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L95 path=RET/S101/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L96, 8); memcpy(&af_w, &af_exp.f_L96, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L96 path=RET/S101/L96 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A98[0], 4); memcpy(&af_w, &af_exp.f_A98[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L97[0] path=RET/S101/A98[0]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A98[1], 4); memcpy(&af_w, &af_exp.f_A98[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L97[1] path=RET/S101/A98[1]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A98[2], 4); memcpy(&af_w, &af_exp.f_A98[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L97[2] path=RET/S101/A98[2]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A100[0], 4); memcpy(&af_w, &af_exp.f_A100[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L99[0] path=RET/S101/A100[0]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A100[1], 4); memcpy(&af_w, &af_exp.f_A100[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L99[1] path=RET/S101/A100[1]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A100[2], 4); memcpy(&af_w, &af_exp.f_A100[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L99[2] path=RET/S101/A100[2]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A100[3], 4); memcpy(&af_w, &af_exp.f_A100[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L99[3] path=RET/S101/A100[3]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S4.f_L0, 2); memcpy(&af_w, &af_wc_P0.v.f_S4.f_L0, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S15/S4/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S4.f_A2[0], 4); memcpy(&af_w, &af_wc_P0.v.f_S4.f_A2[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=P0/S15/S4/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S4.f_L3, 8); memcpy(&af_w, &af_wc_P0.v.f_S4.f_L3, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=P0/S15/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[0], 1); memcpy(&af_w, &af_wc_P0.v.f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P0/S15/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L7, 4); memcpy(&af_w, &af_wc_P0.v.f_L7, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P0/S15/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_L8, 4); memcpy(&af_w, &af_wc_P0.v.f_S14.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P0/S15/S14/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_A10[0], 8); memcpy(&af_w, &af_wc_P0.v.f_S14.f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=P0/S15/S14/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_A10[1], 8); memcpy(&af_w, &af_wc_P0.v.f_S14.f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=P0/S15/S14/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_A10[2], 8); memcpy(&af_w, &af_wc_P0.v.f_S14.f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2] path=P0/S15/S14/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_L11, 2); memcpy(&af_w, &af_wc_P0.v.f_S14.f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=P0/S15/S14/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_L12, 1); memcpy(&af_w, &af_wc_P0.v.f_S14.f_L12, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=P0/S15/S14/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_L13, 2); memcpy(&af_w, &af_wc_P0.v.f_S14.f_L13, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P0/S15/S14/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A18[0].f_L16, 4); memcpy(&af_w, &af_wc_P1.v.f_A18[0].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[0] path=P1/S31/A18[0]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A18[1].f_L16, 4); memcpy(&af_w, &af_wc_P1.v.f_A18[1].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[1] path=P1/S31/A18[1]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A18[2].f_L16, 4); memcpy(&af_w, &af_wc_P1.v.f_A18[2].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[2] path=P1/S31/A18[2]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A18[3].f_L16, 4); memcpy(&af_w, &af_wc_P1.v.f_A18[3].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[3] path=P1/S31/A18[3]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A20[0], 2); memcpy(&af_w, &af_wc_P1.v.f_S29.f_A20[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=P1/S31/S29/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A20[1], 2); memcpy(&af_w, &af_wc_P1.v.f_S29.f_A20[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=P1/S31/S29/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A20[2], 2); memcpy(&af_w, &af_wc_P1.v.f_S29.f_A20[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2] path=P1/S31/S29/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A20[3], 2); memcpy(&af_w, &af_wc_P1.v.f_S29.f_A20[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3] path=P1/S31/S29/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_S24.f_L21, 4); memcpy(&af_w, &af_wc_P1.v.f_S29.f_S24.f_L21, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=P1/S31/S29/S24/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_S24.f_A23[0], 4); memcpy(&af_w, &af_wc_P1.v.f_S29.f_S24.f_A23[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=P1/S31/S29/S24/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_S24.f_A23[1], 4); memcpy(&af_w, &af_wc_P1.v.f_S29.f_S24.f_A23[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[1] path=P1/S31/S29/S24/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A26[0], 1); memcpy(&af_w, &af_wc_P1.v.f_S29.f_A26[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[0] path=P1/S31/S29/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A26[1], 1); memcpy(&af_w, &af_wc_P1.v.f_S29.f_A26[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[1] path=P1/S31/S29/A26[1]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A26[2], 1); memcpy(&af_w, &af_wc_P1.v.f_S29.f_A26[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[2] path=P1/S31/S29/A26[2]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_L27, 2); memcpy(&af_w, &af_wc_P1.v.f_S29.f_L27, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P1/S31/S29/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_L28, 8); memcpy(&af_w, &af_wc_P1.v.f_S29.f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=P1/S31/S29/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L30, 4); memcpy(&af_w, &af_wc_P1.v.f_L30, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=P1/S31/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L32, 4); memcpy(&af_w, &af_wc_P2.v.f_L32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P2/S36/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L33, 4); memcpy(&af_w, &af_wc_P2.v.f_L33, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P2/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L34, 1); memcpy(&af_w, &af_wc_P2.v.f_L34, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=P2/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L35, 8); memcpy(&af_w, &af_wc_P2.v.f_L35, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=P2/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_S41.f_L37, 8); memcpy(&af_w, &af_wc_P3.v.f_S45.f_S41.f_L37, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=P3/S59/S45/S41/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_S41.f_L38, 4); memcpy(&af_w, &af_wc_P3.v.f_S45.f_S41.f_L38, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38 path=P3/S59/S45/S41/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_S41.f_A40[0], 4); memcpy(&af_w, &af_wc_P3.v.f_S45.f_S41.f_A40[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39[0] path=P3/S59/S45/S41/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_S41.f_A40[1], 4); memcpy(&af_w, &af_wc_P3.v.f_S45.f_S41.f_A40[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39[1] path=P3/S59/S45/S41/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_L42, 4); memcpy(&af_w, &af_wc_P3.v.f_S45.f_L42, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=P3/S59/S45/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_L43, 8); memcpy(&af_w, &af_wc_P3.v.f_S45.f_L43, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=P3/S59/S45/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_L44, 4); memcpy(&af_w, &af_wc_P3.v.f_S45.f_L44, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=P3/S59/S45/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L46, 8); memcpy(&af_w, &af_wc_P3.v.f_L46, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46 path=P3/S59/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S50.f_L47, 1); memcpy(&af_w, &af_wc_P3.v.f_S50.f_L47, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=P3/S59/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S50.f_L48, 1); memcpy(&af_w, &af_wc_P3.v.f_S50.f_L48, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=P3/S59/S50/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S50.f_L49, 2); memcpy(&af_w, &af_wc_P3.v.f_S50.f_L49, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=P3/S59/S50/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A52[0], 4); memcpy(&af_w, &af_wc_P3.v.f_A58[0].f_A52[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0][0] path=P3/S59/A58[0]/S57/A52[0]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A52[1], 4); memcpy(&af_w, &af_wc_P3.v.f_A58[0].f_A52[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0][1] path=P3/S59/A58[0]/S57/A52[1]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A52[2], 4); memcpy(&af_w, &af_wc_P3.v.f_A58[0].f_A52[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0][2] path=P3/S59/A58[0]/S57/A52[2]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A52[3], 4); memcpy(&af_w, &af_wc_P3.v.f_A58[0].f_A52[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0][3] path=P3/S59/A58[0]/S57/A52[3]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A54[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A58[0].f_A54[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[0][0] path=P3/S59/A58[0]/S57/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A54[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A58[0].f_A54[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[0][1] path=P3/S59/A58[0]/S57/A54[1]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A56[0], 2); memcpy(&af_w, &af_wc_P3.v.f_A58[0].f_A56[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[0][0] path=P3/S59/A58[0]/S57/A56[0]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A56[1], 2); memcpy(&af_w, &af_wc_P3.v.f_A58[0].f_A56[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[0][1] path=P3/S59/A58[0]/S57/A56[1]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L60, 2); memcpy(&af_w, &af_wc_P4.v.f_L60, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=P4/S70/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L61, 2); memcpy(&af_w, &af_wc_P4.v.f_L61, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=P4/S70/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L62, 8); memcpy(&af_w, &af_wc_P4.v.f_L62, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62 path=P4/S70/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[0].f_A64[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[0].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0][0] path=P4/S70/A68[0]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[0].f_A64[1], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[0].f_A64[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0][1] path=P4/S70/A68[0]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[0].f_A66[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[0].f_A66[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[0][0] path=P4/S70/A68[0]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[1].f_A64[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[1].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1][0] path=P4/S70/A68[1]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[1].f_A64[1], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[1].f_A64[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1][1] path=P4/S70/A68[1]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[1].f_A66[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[1].f_A66[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[1][0] path=P4/S70/A68[1]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[2].f_A64[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[2].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[2][0] path=P4/S70/A68[2]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[2].f_A64[1], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[2].f_A64[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[2][1] path=P4/S70/A68[2]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[2].f_A66[0], 4); memcpy(&af_w, &af_wc_P4.v.f_A68[2].f_A66[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[2][0] path=P4/S70/A68[2]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L69, 4); memcpy(&af_w, &af_wc_P4.v.f_L69, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=P4/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L71, 8); memcpy(&af_w, &af_wc_P5.v.f_L71, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71 path=P5/S76/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L72, 8); memcpy(&af_w, &af_wc_P5.v.f_L72, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L72 path=P5/S76/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A74[0], 8); memcpy(&af_w, &af_wc_P5.v.f_A74[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[0] path=P5/S76/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L75, 4); memcpy(&af_w, &af_wc_P5.v.f_L75, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75 path=P5/S76/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A78[0], 1); memcpy(&af_w, &af_wc_P6.v.f_A78[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L77[0] path=P6/S90/A78[0]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A78[1], 1); memcpy(&af_w, &af_wc_P6.v.f_A78[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L77[1] path=P6/S90/A78[1]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A78[2], 1); memcpy(&af_w, &af_wc_P6.v.f_A78[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L77[2] path=P6/S90/A78[2]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_S81.f_A80[0], 4); memcpy(&af_w, &af_wc_P6.v.f_S88.f_S81.f_A80[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L79[0] path=P6/S90/S88/S81/A80[0]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_A83[0], 8); memcpy(&af_w, &af_wc_P6.v.f_S88.f_A83[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L82[0] path=P6/S90/S88/A83[0]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_A83[1], 8); memcpy(&af_w, &af_wc_P6.v.f_S88.f_A83[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L82[1] path=P6/S90/S88/A83[1]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_A83[2], 8); memcpy(&af_w, &af_wc_P6.v.f_S88.f_A83[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L82[2] path=P6/S90/S88/A83[2]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_L84, 8); memcpy(&af_w, &af_wc_P6.v.f_S88.f_L84, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L84 path=P6/S90/S88/L84 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_A86[0], 2); memcpy(&af_w, &af_wc_P6.v.f_S88.f_A86[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L85[0] path=P6/S90/S88/A86[0]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_L87, 8); memcpy(&af_w, &af_wc_P6.v.f_S88.f_L87, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L87 path=P6/S90/S88/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L89, 8); memcpy(&af_w, &af_wc_P6.v.f_L89, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L89 path=P6/S90/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S4.f_L0, 2); memcpy(&af_w, &af_wp_P0.v.f_S4.f_L0, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S15/S4/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S4.f_A2[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S4.f_A2[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=preserve:P0/S15/S4/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S4.f_L3, 8); memcpy(&af_w, &af_wp_P0.v.f_S4.f_L3, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L3 path=preserve:P0/S15/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_A6[0], 1); memcpy(&af_w, &af_wp_P0.v.f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P0/S15/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L7, 4); memcpy(&af_w, &af_wp_P0.v.f_L7, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P0/S15/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S14.f_L8, 4); memcpy(&af_w, &af_wp_P0.v.f_S14.f_L8, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P0/S15/S14/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S14.f_A10[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S14.f_A10[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[0] path=preserve:P0/S15/S14/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S14.f_A10[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S14.f_A10[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[1] path=preserve:P0/S15/S14/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S14.f_A10[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S14.f_A10[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9[2] path=preserve:P0/S15/S14/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S14.f_L11, 2); memcpy(&af_w, &af_wp_P0.v.f_S14.f_L11, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11 path=preserve:P0/S15/S14/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S14.f_L12, 1); memcpy(&af_w, &af_wp_P0.v.f_S14.f_L12, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L12 path=preserve:P0/S15/S14/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S14.f_L13, 2); memcpy(&af_w, &af_wp_P0.v.f_S14.f_L13, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P0/S15/S14/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A18[0].f_L16, 4); memcpy(&af_w, &af_wp_P1.v.f_A18[0].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[0] path=preserve:P1/S31/A18[0]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A18[1].f_L16, 4); memcpy(&af_w, &af_wp_P1.v.f_A18[1].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[1] path=preserve:P1/S31/A18[1]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A18[2].f_L16, 4); memcpy(&af_w, &af_wp_P1.v.f_A18[2].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[2] path=preserve:P1/S31/A18[2]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A18[3].f_L16, 4); memcpy(&af_w, &af_wp_P1.v.f_A18[3].f_L16, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[3] path=preserve:P1/S31/A18[3]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_A20[0], 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A20[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[0] path=preserve:P1/S31/S29/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_A20[1], 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A20[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[1] path=preserve:P1/S31/S29/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_A20[2], 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A20[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[2] path=preserve:P1/S31/S29/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_A20[3], 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A20[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19[3] path=preserve:P1/S31/S29/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_S24.f_L21, 4); memcpy(&af_w, &af_wp_P1.v.f_S29.f_S24.f_L21, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21 path=preserve:P1/S31/S29/S24/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_S24.f_A23[0], 4); memcpy(&af_w, &af_wp_P1.v.f_S29.f_S24.f_A23[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[0] path=preserve:P1/S31/S29/S24/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_S24.f_A23[1], 4); memcpy(&af_w, &af_wp_P1.v.f_S29.f_S24.f_A23[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22[1] path=preserve:P1/S31/S29/S24/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_A26[0], 1); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A26[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[0] path=preserve:P1/S31/S29/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_A26[1], 1); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A26[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[1] path=preserve:P1/S31/S29/A26[1]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_A26[2], 1); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A26[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L25[2] path=preserve:P1/S31/S29/A26[2]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_L27, 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_L27, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P1/S31/S29/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S29.f_L28, 8); memcpy(&af_w, &af_wp_P1.v.f_S29.f_L28, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L28 path=preserve:P1/S31/S29/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_L30, 4); memcpy(&af_w, &af_wp_P1.v.f_L30, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=preserve:P1/S31/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L32, 4); memcpy(&af_w, &af_wp_P2.v.f_L32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P2/S36/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L33, 4); memcpy(&af_w, &af_wp_P2.v.f_L33, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P2/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L34, 1); memcpy(&af_w, &af_wp_P2.v.f_L34, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34 path=preserve:P2/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L35, 8); memcpy(&af_w, &af_wp_P2.v.f_L35, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L35 path=preserve:P2/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S45.f_S41.f_L37, 8); memcpy(&af_w, &af_wp_P3.v.f_S45.f_S41.f_L37, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=preserve:P3/S59/S45/S41/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S45.f_S41.f_L38, 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_S41.f_L38, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L38 path=preserve:P3/S59/S45/S41/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S45.f_S41.f_A40[0], 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_S41.f_A40[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39[0] path=preserve:P3/S59/S45/S41/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S45.f_S41.f_A40[1], 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_S41.f_A40[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L39[1] path=preserve:P3/S59/S45/S41/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S45.f_L42, 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_L42, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42 path=preserve:P3/S59/S45/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S45.f_L43, 8); memcpy(&af_w, &af_wp_P3.v.f_S45.f_L43, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43 path=preserve:P3/S59/S45/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S45.f_L44, 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_L44, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L44 path=preserve:P3/S59/S45/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L46, 8); memcpy(&af_w, &af_wp_P3.v.f_L46, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46 path=preserve:P3/S59/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S50.f_L47, 1); memcpy(&af_w, &af_wp_P3.v.f_S50.f_L47, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L47 path=preserve:P3/S59/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S50.f_L48, 1); memcpy(&af_w, &af_wp_P3.v.f_S50.f_L48, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=preserve:P3/S59/S50/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S50.f_L49, 2); memcpy(&af_w, &af_wp_P3.v.f_S50.f_L49, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=preserve:P3/S59/S50/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A58[0].f_A52[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A52[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0][0] path=preserve:P3/S59/A58[0]/S57/A52[0]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A58[0].f_A52[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A52[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0][1] path=preserve:P3/S59/A58[0]/S57/A52[1]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A58[0].f_A52[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A52[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0][2] path=preserve:P3/S59/A58[0]/S57/A52[2]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A58[0].f_A52[3], 4); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A52[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0][3] path=preserve:P3/S59/A58[0]/S57/A52[3]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A58[0].f_A54[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A54[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[0][0] path=preserve:P3/S59/A58[0]/S57/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A58[0].f_A54[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A54[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L53[0][1] path=preserve:P3/S59/A58[0]/S57/A54[1]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A58[0].f_A56[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A56[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[0][0] path=preserve:P3/S59/A58[0]/S57/A56[0]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A58[0].f_A56[1], 2); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A56[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55[0][1] path=preserve:P3/S59/A58[0]/S57/A56[1]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L60, 2); memcpy(&af_w, &af_wp_P4.v.f_L60, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=preserve:P4/S70/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L61, 2); memcpy(&af_w, &af_wp_P4.v.f_L61, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=preserve:P4/S70/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L62, 8); memcpy(&af_w, &af_wp_P4.v.f_L62, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L62 path=preserve:P4/S70/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[0].f_A64[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[0].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0][0] path=preserve:P4/S70/A68[0]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[0].f_A64[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[0].f_A64[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0][1] path=preserve:P4/S70/A68[0]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[0].f_A66[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[0].f_A66[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[0][0] path=preserve:P4/S70/A68[0]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[1].f_A64[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[1].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1][0] path=preserve:P4/S70/A68[1]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[1].f_A64[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[1].f_A64[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1][1] path=preserve:P4/S70/A68[1]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[1].f_A66[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[1].f_A66[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[1][0] path=preserve:P4/S70/A68[1]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[2].f_A64[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[2].f_A64[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[2][0] path=preserve:P4/S70/A68[2]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[2].f_A64[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[2].f_A64[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[2][1] path=preserve:P4/S70/A68[2]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_A68[2].f_A66[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[2].f_A66[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65[2][0] path=preserve:P4/S70/A68[2]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v.f_L69, 4); memcpy(&af_w, &af_wp_P4.v.f_L69, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=preserve:P4/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L71, 8); memcpy(&af_w, &af_wp_P5.v.f_L71, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71 path=preserve:P5/S76/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L72, 8); memcpy(&af_w, &af_wp_P5.v.f_L72, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L72 path=preserve:P5/S76/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_A74[0], 8); memcpy(&af_w, &af_wp_P5.v.f_A74[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[0] path=preserve:P5/S76/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L75, 4); memcpy(&af_w, &af_wp_P5.v.f_L75, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75 path=preserve:P5/S76/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A78[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A78[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L77[0] path=preserve:P6/S90/A78[0]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A78[1], 1); memcpy(&af_w, &af_wp_P6.v.f_A78[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L77[1] path=preserve:P6/S90/A78[1]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A78[2], 1); memcpy(&af_w, &af_wp_P6.v.f_A78[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L77[2] path=preserve:P6/S90/A78[2]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S88.f_S81.f_A80[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S88.f_S81.f_A80[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L79[0] path=preserve:P6/S90/S88/S81/A80[0]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S88.f_A83[0], 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_A83[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L82[0] path=preserve:P6/S90/S88/A83[0]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S88.f_A83[1], 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_A83[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L82[1] path=preserve:P6/S90/S88/A83[1]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S88.f_A83[2], 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_A83[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L82[2] path=preserve:P6/S90/S88/A83[2]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S88.f_L84, 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_L84, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L84 path=preserve:P6/S90/S88/L84 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S88.f_A86[0], 2); memcpy(&af_w, &af_wp_P6.v.f_S88.f_A86[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L85[0] path=preserve:P6/S90/S88/A86[0]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_S88.f_L87, 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_L87, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L87 path=preserve:P6/S90/S88/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L89, 8); memcpy(&af_w, &af_wp_P6.v.f_L89, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L89 path=preserve:P6/S90/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[0], 8); memcpy(&af_w, &af_exp.f_A92[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L91[0] path=RET/S101/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[1], 8); memcpy(&af_w, &af_exp.f_A92[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L91[1] path=RET/S101/A92[1]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[2], 8); memcpy(&af_w, &af_exp.f_A92[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L91[2] path=RET/S101/A92[2]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A94[0], 8); memcpy(&af_w, &af_exp.f_A94[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L93[0] path=RET/S101/A94[0]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A94[1], 8); memcpy(&af_w, &af_exp.f_A94[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L93[1] path=RET/S101/A94[1]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A94[2], 8); memcpy(&af_w, &af_exp.f_A94[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L93[2] path=RET/S101/A94[2]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L95, 8); memcpy(&af_w, &af_exp.f_L95, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L95 path=RET/S101/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L96, 8); memcpy(&af_w, &af_exp.f_L96, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L96 path=RET/S101/L96 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[0], 4); memcpy(&af_w, &af_exp.f_A98[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L97[0] path=RET/S101/A98[0]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[1], 4); memcpy(&af_w, &af_exp.f_A98[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L97[1] path=RET/S101/A98[1]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[2], 4); memcpy(&af_w, &af_exp.f_A98[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L97[2] path=RET/S101/A98[2]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A100[0], 4); memcpy(&af_w, &af_exp.f_A100[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L99[0] path=RET/S101/A100[0]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A100[1], 4); memcpy(&af_w, &af_exp.f_A100[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L99[1] path=RET/S101/A100[1]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A100[2], 4); memcpy(&af_w, &af_exp.f_A100[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L99[2] path=RET/S101/A100[2]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A100[3], 4); memcpy(&af_w, &af_exp.f_A100[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L99[3] path=RET/S101/A100[3]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S4.f_L0, 2); memcpy(&af_w, &af_wl_P0.v.f_S4.f_L0, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S15/S4/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S4.f_A2[0], 4); memcpy(&af_w, &af_wl_P0.v.f_S4.f_A2[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=P0/S15/S4/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S4.f_L3, 8); memcpy(&af_w, &af_wl_P0.v.f_S4.f_L3, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=P0/S15/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_A6[0], 1); memcpy(&af_w, &af_wl_P0.v.f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P0/S15/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L7, 4); memcpy(&af_w, &af_wl_P0.v.f_L7, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P0/S15/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_L8, 4); memcpy(&af_w, &af_wl_P0.v.f_S14.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P0/S15/S14/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_A10[0], 8); memcpy(&af_w, &af_wl_P0.v.f_S14.f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=P0/S15/S14/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_A10[1], 8); memcpy(&af_w, &af_wl_P0.v.f_S14.f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=P0/S15/S14/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_A10[2], 8); memcpy(&af_w, &af_wl_P0.v.f_S14.f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2] path=P0/S15/S14/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_L11, 2); memcpy(&af_w, &af_wl_P0.v.f_S14.f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=P0/S15/S14/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_L12, 1); memcpy(&af_w, &af_wl_P0.v.f_S14.f_L12, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=P0/S15/S14/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S14.f_L13, 2); memcpy(&af_w, &af_wl_P0.v.f_S14.f_L13, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P0/S15/S14/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A18[0].f_L16, 4); memcpy(&af_w, &af_wl_P1.v.f_A18[0].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[0] path=P1/S31/A18[0]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A18[1].f_L16, 4); memcpy(&af_w, &af_wl_P1.v.f_A18[1].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[1] path=P1/S31/A18[1]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A18[2].f_L16, 4); memcpy(&af_w, &af_wl_P1.v.f_A18[2].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[2] path=P1/S31/A18[2]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A18[3].f_L16, 4); memcpy(&af_w, &af_wl_P1.v.f_A18[3].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[3] path=P1/S31/A18[3]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A20[0], 2); memcpy(&af_w, &af_wl_P1.v.f_S29.f_A20[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=P1/S31/S29/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A20[1], 2); memcpy(&af_w, &af_wl_P1.v.f_S29.f_A20[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=P1/S31/S29/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A20[2], 2); memcpy(&af_w, &af_wl_P1.v.f_S29.f_A20[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2] path=P1/S31/S29/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A20[3], 2); memcpy(&af_w, &af_wl_P1.v.f_S29.f_A20[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3] path=P1/S31/S29/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_S24.f_L21, 4); memcpy(&af_w, &af_wl_P1.v.f_S29.f_S24.f_L21, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=P1/S31/S29/S24/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_S24.f_A23[0], 4); memcpy(&af_w, &af_wl_P1.v.f_S29.f_S24.f_A23[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=P1/S31/S29/S24/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_S24.f_A23[1], 4); memcpy(&af_w, &af_wl_P1.v.f_S29.f_S24.f_A23[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[1] path=P1/S31/S29/S24/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A26[0], 1); memcpy(&af_w, &af_wl_P1.v.f_S29.f_A26[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[0] path=P1/S31/S29/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A26[1], 1); memcpy(&af_w, &af_wl_P1.v.f_S29.f_A26[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[1] path=P1/S31/S29/A26[1]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_A26[2], 1); memcpy(&af_w, &af_wl_P1.v.f_S29.f_A26[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[2] path=P1/S31/S29/A26[2]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_L27, 2); memcpy(&af_w, &af_wl_P1.v.f_S29.f_L27, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P1/S31/S29/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S29.f_L28, 8); memcpy(&af_w, &af_wl_P1.v.f_S29.f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=P1/S31/S29/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_L30, 4); memcpy(&af_w, &af_wl_P1.v.f_L30, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=P1/S31/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L32, 4); memcpy(&af_w, &af_wl_P2.v.f_L32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P2/S36/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L33, 4); memcpy(&af_w, &af_wl_P2.v.f_L33, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P2/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L34, 1); memcpy(&af_w, &af_wl_P2.v.f_L34, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=P2/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L35, 8); memcpy(&af_w, &af_wl_P2.v.f_L35, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=P2/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_S41.f_L37, 8); memcpy(&af_w, &af_wl_P3.v.f_S45.f_S41.f_L37, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=P3/S59/S45/S41/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_S41.f_L38, 4); memcpy(&af_w, &af_wl_P3.v.f_S45.f_S41.f_L38, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38 path=P3/S59/S45/S41/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_S41.f_A40[0], 4); memcpy(&af_w, &af_wl_P3.v.f_S45.f_S41.f_A40[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39[0] path=P3/S59/S45/S41/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_S41.f_A40[1], 4); memcpy(&af_w, &af_wl_P3.v.f_S45.f_S41.f_A40[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39[1] path=P3/S59/S45/S41/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_L42, 4); memcpy(&af_w, &af_wl_P3.v.f_S45.f_L42, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=P3/S59/S45/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_L43, 8); memcpy(&af_w, &af_wl_P3.v.f_S45.f_L43, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=P3/S59/S45/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S45.f_L44, 4); memcpy(&af_w, &af_wl_P3.v.f_S45.f_L44, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=P3/S59/S45/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L46, 8); memcpy(&af_w, &af_wl_P3.v.f_L46, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46 path=P3/S59/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S50.f_L47, 1); memcpy(&af_w, &af_wl_P3.v.f_S50.f_L47, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=P3/S59/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S50.f_L48, 1); memcpy(&af_w, &af_wl_P3.v.f_S50.f_L48, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=P3/S59/S50/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S50.f_L49, 2); memcpy(&af_w, &af_wl_P3.v.f_S50.f_L49, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=P3/S59/S50/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A52[0], 4); memcpy(&af_w, &af_wl_P3.v.f_A58[0].f_A52[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0][0] path=P3/S59/A58[0]/S57/A52[0]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A52[1], 4); memcpy(&af_w, &af_wl_P3.v.f_A58[0].f_A52[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0][1] path=P3/S59/A58[0]/S57/A52[1]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A52[2], 4); memcpy(&af_w, &af_wl_P3.v.f_A58[0].f_A52[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0][2] path=P3/S59/A58[0]/S57/A52[2]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A52[3], 4); memcpy(&af_w, &af_wl_P3.v.f_A58[0].f_A52[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0][3] path=P3/S59/A58[0]/S57/A52[3]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A54[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A58[0].f_A54[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[0][0] path=P3/S59/A58[0]/S57/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A54[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A58[0].f_A54[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[0][1] path=P3/S59/A58[0]/S57/A54[1]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A56[0], 2); memcpy(&af_w, &af_wl_P3.v.f_A58[0].f_A56[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[0][0] path=P3/S59/A58[0]/S57/A56[0]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A58[0].f_A56[1], 2); memcpy(&af_w, &af_wl_P3.v.f_A58[0].f_A56[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[0][1] path=P3/S59/A58[0]/S57/A56[1]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L60, 2); memcpy(&af_w, &af_wl_P4.v.f_L60, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=P4/S70/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L61, 2); memcpy(&af_w, &af_wl_P4.v.f_L61, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=P4/S70/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L62, 8); memcpy(&af_w, &af_wl_P4.v.f_L62, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62 path=P4/S70/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[0].f_A64[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[0].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0][0] path=P4/S70/A68[0]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[0].f_A64[1], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[0].f_A64[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0][1] path=P4/S70/A68[0]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[0].f_A66[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[0].f_A66[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[0][0] path=P4/S70/A68[0]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[1].f_A64[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[1].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1][0] path=P4/S70/A68[1]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[1].f_A64[1], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[1].f_A64[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1][1] path=P4/S70/A68[1]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[1].f_A66[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[1].f_A66[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[1][0] path=P4/S70/A68[1]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[2].f_A64[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[2].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[2][0] path=P4/S70/A68[2]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[2].f_A64[1], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[2].f_A64[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[2][1] path=P4/S70/A68[2]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_A68[2].f_A66[0], 4); memcpy(&af_w, &af_wl_P4.v.f_A68[2].f_A66[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[2][0] path=P4/S70/A68[2]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4.f_L69, 4); memcpy(&af_w, &af_wl_P4.v.f_L69, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=P4/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L71, 8); memcpy(&af_w, &af_wl_P5.v.f_L71, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71 path=P5/S76/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L72, 8); memcpy(&af_w, &af_wl_P5.v.f_L72, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L72 path=P5/S76/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_A74[0], 8); memcpy(&af_w, &af_wl_P5.v.f_A74[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[0] path=P5/S76/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L75, 4); memcpy(&af_w, &af_wl_P5.v.f_L75, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75 path=P5/S76/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A78[0], 1); memcpy(&af_w, &af_wl_P6.v.f_A78[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L77[0] path=P6/S90/A78[0]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A78[1], 1); memcpy(&af_w, &af_wl_P6.v.f_A78[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L77[1] path=P6/S90/A78[1]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A78[2], 1); memcpy(&af_w, &af_wl_P6.v.f_A78[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L77[2] path=P6/S90/A78[2]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_S81.f_A80[0], 4); memcpy(&af_w, &af_wl_P6.v.f_S88.f_S81.f_A80[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L79[0] path=P6/S90/S88/S81/A80[0]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_A83[0], 8); memcpy(&af_w, &af_wl_P6.v.f_S88.f_A83[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L82[0] path=P6/S90/S88/A83[0]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_A83[1], 8); memcpy(&af_w, &af_wl_P6.v.f_S88.f_A83[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L82[1] path=P6/S90/S88/A83[1]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_A83[2], 8); memcpy(&af_w, &af_wl_P6.v.f_S88.f_A83[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L82[2] path=P6/S90/S88/A83[2]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_L84, 8); memcpy(&af_w, &af_wl_P6.v.f_S88.f_L84, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L84 path=P6/S90/S88/L84 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_A86[0], 2); memcpy(&af_w, &af_wl_P6.v.f_S88.f_A86[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L85[0] path=P6/S90/S88/A86[0]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_S88.f_L87, 8); memcpy(&af_w, &af_wl_P6.v.f_S88.f_L87, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L87 path=P6/S90/S88/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L89, 8); memcpy(&af_w, &af_wl_P6.v.f_L89, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L89 path=P6/S90/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S4.f_L0, 2); memcpy(&af_w, &af_wp_P0.v.f_S4.f_L0, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S15/S4/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S4.f_A2[0], 4); memcpy(&af_w, &af_wp_P0.v.f_S4.f_A2[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=preserve-closure:P0/S15/S4/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S4.f_L3, 8); memcpy(&af_w, &af_wp_P0.v.f_S4.f_L3, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L3 path=preserve-closure:P0/S15/S4/L3 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_A6[0], 1); memcpy(&af_w, &af_wp_P0.v.f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P0/S15/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L7, 4); memcpy(&af_w, &af_wp_P0.v.f_L7, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P0/S15/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S14.f_L8, 4); memcpy(&af_w, &af_wp_P0.v.f_S14.f_L8, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P0/S15/S14/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S14.f_A10[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S14.f_A10[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[0] path=preserve-closure:P0/S15/S14/A10[0]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S14.f_A10[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S14.f_A10[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[1] path=preserve-closure:P0/S15/S14/A10[1]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S14.f_A10[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S14.f_A10[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9[2] path=preserve-closure:P0/S15/S14/A10[2]/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S14.f_L11, 2); memcpy(&af_w, &af_wp_P0.v.f_S14.f_L11, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11 path=preserve-closure:P0/S15/S14/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S14.f_L12, 1); memcpy(&af_w, &af_wp_P0.v.f_S14.f_L12, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L12 path=preserve-closure:P0/S15/S14/L12 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S14.f_L13, 2); memcpy(&af_w, &af_wp_P0.v.f_S14.f_L13, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P0/S15/S14/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A18[0].f_L16, 4); memcpy(&af_w, &af_wp_P1.v.f_A18[0].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[0] path=preserve-closure:P1/S31/A18[0]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A18[1].f_L16, 4); memcpy(&af_w, &af_wp_P1.v.f_A18[1].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[1] path=preserve-closure:P1/S31/A18[1]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A18[2].f_L16, 4); memcpy(&af_w, &af_wp_P1.v.f_A18[2].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[2] path=preserve-closure:P1/S31/A18[2]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A18[3].f_L16, 4); memcpy(&af_w, &af_wp_P1.v.f_A18[3].f_L16, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[3] path=preserve-closure:P1/S31/A18[3]/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_A20[0], 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A20[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[0] path=preserve-closure:P1/S31/S29/A20[0]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_A20[1], 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A20[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[1] path=preserve-closure:P1/S31/S29/A20[1]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_A20[2], 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A20[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[2] path=preserve-closure:P1/S31/S29/A20[2]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_A20[3], 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A20[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19[3] path=preserve-closure:P1/S31/S29/A20[3]/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_S24.f_L21, 4); memcpy(&af_w, &af_wp_P1.v.f_S29.f_S24.f_L21, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21 path=preserve-closure:P1/S31/S29/S24/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_S24.f_A23[0], 4); memcpy(&af_w, &af_wp_P1.v.f_S29.f_S24.f_A23[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[0] path=preserve-closure:P1/S31/S29/S24/A23[0]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_S24.f_A23[1], 4); memcpy(&af_w, &af_wp_P1.v.f_S29.f_S24.f_A23[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22[1] path=preserve-closure:P1/S31/S29/S24/A23[1]/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_A26[0], 1); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A26[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[0] path=preserve-closure:P1/S31/S29/A26[0]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_A26[1], 1); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A26[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[1] path=preserve-closure:P1/S31/S29/A26[1]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_A26[2], 1); memcpy(&af_w, &af_wp_P1.v.f_S29.f_A26[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L25[2] path=preserve-closure:P1/S31/S29/A26[2]/L25 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_L27, 2); memcpy(&af_w, &af_wp_P1.v.f_S29.f_L27, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P1/S31/S29/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S29.f_L28, 8); memcpy(&af_w, &af_wp_P1.v.f_S29.f_L28, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L28 path=preserve-closure:P1/S31/S29/L28 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_L30, 4); memcpy(&af_w, &af_wp_P1.v.f_L30, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=preserve-closure:P1/S31/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L32, 4); memcpy(&af_w, &af_wp_P2.v.f_L32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P2/S36/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L33, 4); memcpy(&af_w, &af_wp_P2.v.f_L33, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P2/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L34, 1); memcpy(&af_w, &af_wp_P2.v.f_L34, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34 path=preserve-closure:P2/S36/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L35, 8); memcpy(&af_w, &af_wp_P2.v.f_L35, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L35 path=preserve-closure:P2/S36/L35 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S45.f_S41.f_L37, 8); memcpy(&af_w, &af_wp_P3.v.f_S45.f_S41.f_L37, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=preserve-closure:P3/S59/S45/S41/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S45.f_S41.f_L38, 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_S41.f_L38, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L38 path=preserve-closure:P3/S59/S45/S41/L38 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S45.f_S41.f_A40[0], 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_S41.f_A40[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39[0] path=preserve-closure:P3/S59/S45/S41/A40[0]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S45.f_S41.f_A40[1], 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_S41.f_A40[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L39[1] path=preserve-closure:P3/S59/S45/S41/A40[1]/L39 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S45.f_L42, 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_L42, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42 path=preserve-closure:P3/S59/S45/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S45.f_L43, 8); memcpy(&af_w, &af_wp_P3.v.f_S45.f_L43, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43 path=preserve-closure:P3/S59/S45/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S45.f_L44, 4); memcpy(&af_w, &af_wp_P3.v.f_S45.f_L44, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L44 path=preserve-closure:P3/S59/S45/L44 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L46, 8); memcpy(&af_w, &af_wp_P3.v.f_L46, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46 path=preserve-closure:P3/S59/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S50.f_L47, 1); memcpy(&af_w, &af_wp_P3.v.f_S50.f_L47, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L47 path=preserve-closure:P3/S59/S50/L47 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S50.f_L48, 1); memcpy(&af_w, &af_wp_P3.v.f_S50.f_L48, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=preserve-closure:P3/S59/S50/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S50.f_L49, 2); memcpy(&af_w, &af_wp_P3.v.f_S50.f_L49, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=preserve-closure:P3/S59/S50/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A58[0].f_A52[0], 4); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A52[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0][0] path=preserve-closure:P3/S59/A58[0]/S57/A52[0]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A58[0].f_A52[1], 4); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A52[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0][1] path=preserve-closure:P3/S59/A58[0]/S57/A52[1]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A58[0].f_A52[2], 4); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A52[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0][2] path=preserve-closure:P3/S59/A58[0]/S57/A52[2]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A58[0].f_A52[3], 4); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A52[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0][3] path=preserve-closure:P3/S59/A58[0]/S57/A52[3]/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A58[0].f_A54[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A54[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[0][0] path=preserve-closure:P3/S59/A58[0]/S57/A54[0]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A58[0].f_A54[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A54[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L53[0][1] path=preserve-closure:P3/S59/A58[0]/S57/A54[1]/L53 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A58[0].f_A56[0], 2); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A56[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[0][0] path=preserve-closure:P3/S59/A58[0]/S57/A56[0]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A58[0].f_A56[1], 2); memcpy(&af_w, &af_wp_P3.v.f_A58[0].f_A56[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55[0][1] path=preserve-closure:P3/S59/A58[0]/S57/A56[1]/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L60, 2); memcpy(&af_w, &af_wp_P4.v.f_L60, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=preserve-closure:P4/S70/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L61, 2); memcpy(&af_w, &af_wp_P4.v.f_L61, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=preserve-closure:P4/S70/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L62, 8); memcpy(&af_w, &af_wp_P4.v.f_L62, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L62 path=preserve-closure:P4/S70/L62 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[0].f_A64[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[0].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0][0] path=preserve-closure:P4/S70/A68[0]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[0].f_A64[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[0].f_A64[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0][1] path=preserve-closure:P4/S70/A68[0]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[0].f_A66[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[0].f_A66[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[0][0] path=preserve-closure:P4/S70/A68[0]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[1].f_A64[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[1].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1][0] path=preserve-closure:P4/S70/A68[1]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[1].f_A64[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[1].f_A64[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1][1] path=preserve-closure:P4/S70/A68[1]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[1].f_A66[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[1].f_A66[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[1][0] path=preserve-closure:P4/S70/A68[1]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[2].f_A64[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[2].f_A64[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[2][0] path=preserve-closure:P4/S70/A68[2]/S67/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[2].f_A64[1], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[2].f_A64[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[2][1] path=preserve-closure:P4/S70/A68[2]/S67/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_A68[2].f_A66[0], 4); memcpy(&af_w, &af_wp_P4.v.f_A68[2].f_A66[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65[2][0] path=preserve-closure:P4/S70/A68[2]/S67/A66[0]/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v.f_L69, 4); memcpy(&af_w, &af_wp_P4.v.f_L69, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=preserve-closure:P4/S70/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L71, 8); memcpy(&af_w, &af_wp_P5.v.f_L71, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71 path=preserve-closure:P5/S76/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L72, 8); memcpy(&af_w, &af_wp_P5.v.f_L72, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L72 path=preserve-closure:P5/S76/L72 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_A74[0], 8); memcpy(&af_w, &af_wp_P5.v.f_A74[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[0] path=preserve-closure:P5/S76/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L75, 4); memcpy(&af_w, &af_wp_P5.v.f_L75, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75 path=preserve-closure:P5/S76/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A78[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A78[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L77[0] path=preserve-closure:P6/S90/A78[0]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A78[1], 1); memcpy(&af_w, &af_wp_P6.v.f_A78[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L77[1] path=preserve-closure:P6/S90/A78[1]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A78[2], 1); memcpy(&af_w, &af_wp_P6.v.f_A78[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L77[2] path=preserve-closure:P6/S90/A78[2]/L77 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S88.f_S81.f_A80[0], 4); memcpy(&af_w, &af_wp_P6.v.f_S88.f_S81.f_A80[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L79[0] path=preserve-closure:P6/S90/S88/S81/A80[0]/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S88.f_A83[0], 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_A83[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L82[0] path=preserve-closure:P6/S90/S88/A83[0]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S88.f_A83[1], 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_A83[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L82[1] path=preserve-closure:P6/S90/S88/A83[1]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S88.f_A83[2], 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_A83[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L82[2] path=preserve-closure:P6/S90/S88/A83[2]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S88.f_L84, 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_L84, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L84 path=preserve-closure:P6/S90/S88/L84 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S88.f_A86[0], 2); memcpy(&af_w, &af_wp_P6.v.f_S88.f_A86[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L85[0] path=preserve-closure:P6/S90/S88/A86[0]/L85 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_S88.f_L87, 8); memcpy(&af_w, &af_wp_P6.v.f_S88.f_L87, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L87 path=preserve-closure:P6/S90/S88/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L89, 8); memcpy(&af_w, &af_wp_P6.v.f_L89, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L89 path=preserve-closure:P6/S90/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A92[0], 8); memcpy(&af_w, &af_exp.f_A92[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L91[0] path=RET/S101/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A92[1], 8); memcpy(&af_w, &af_exp.f_A92[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L91[1] path=RET/S101/A92[1]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A92[2], 8); memcpy(&af_w, &af_exp.f_A92[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L91[2] path=RET/S101/A92[2]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A94[0], 8); memcpy(&af_w, &af_exp.f_A94[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L93[0] path=RET/S101/A94[0]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A94[1], 8); memcpy(&af_w, &af_exp.f_A94[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L93[1] path=RET/S101/A94[1]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A94[2], 8); memcpy(&af_w, &af_exp.f_A94[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L93[2] path=RET/S101/A94[2]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L95, 8); memcpy(&af_w, &af_exp.f_L95, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L95 path=RET/S101/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L96, 8); memcpy(&af_w, &af_exp.f_L96, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L96 path=RET/S101/L96 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A98[0], 4); memcpy(&af_w, &af_exp.f_A98[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L97[0] path=RET/S101/A98[0]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A98[1], 4); memcpy(&af_w, &af_exp.f_A98[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L97[1] path=RET/S101/A98[1]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A98[2], 4); memcpy(&af_w, &af_exp.f_A98[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L97[2] path=RET/S101/A98[2]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A100[0], 4); memcpy(&af_w, &af_exp.f_A100[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L99[0] path=RET/S101/A100[0]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A100[1], 4); memcpy(&af_w, &af_exp.f_A100[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L99[1] path=RET/S101/A100[1]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A100[2], 4); memcpy(&af_w, &af_exp.f_A100[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L99[2] path=RET/S101/A100[2]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A100[3], 4); memcpy(&af_w, &af_exp.f_A100[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L99[3] path=RET/S101/A100[3]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A92[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L91[0] path=cross:RET/S101/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A92[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L91[1] path=cross:RET/S101/A92[1]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A92[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L91[2] path=cross:RET/S101/A92[2]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A94[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A94[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L93[0] path=cross:RET/S101/A94[0]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A94[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A94[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L93[1] path=cross:RET/S101/A94[1]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A94[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A94[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L93[2] path=cross:RET/S101/A94[2]/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L95, 8); memcpy(&af_w, &af_rc_cl.v.f_L95, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L95 path=cross:RET/S101/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L96, 8); memcpy(&af_w, &af_rc_cl.v.f_L96, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L96 path=cross:RET/S101/L96 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A98[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L97[0] path=cross:RET/S101/A98[0]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A98[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L97[1] path=cross:RET/S101/A98[1]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A98[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L97[2] path=cross:RET/S101/A98[2]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A100[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A100[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L99[0] path=cross:RET/S101/A100[0]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A100[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A100[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L99[1] path=cross:RET/S101/A100[1]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A100[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A100[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L99[2] path=cross:RET/S101/A100[2]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A100[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A100[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L99[3] path=cross:RET/S101/A100[3]/L99 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
