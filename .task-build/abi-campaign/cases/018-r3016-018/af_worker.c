/* AUTO-GENERATED two-direction oracle worker for case r3016-018. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10);
extern af_arg_P0_t af_obs_P0;
extern af_arg_P1_t af_obs_P1;
extern af_arg_P2_t af_obs_P2;
extern af_arg_P3_t af_obs_P3;
extern af_arg_P4_t af_obs_P4;
extern af_arg_P5_t af_obs_P5;
extern af_arg_P6_t af_obs_P6;
extern af_arg_P7_t af_obs_P7;
extern af_arg_P8_t af_obs_P8;
extern af_arg_P9_t af_obs_P9;
extern af_arg_P10_t af_obs_P10;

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

static ffi_type *af_ffi_S3_el[] = {
    &ffi_type_uint64,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S3 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S3_el };

static ffi_type *af_ffi_S9_el[] = {
    &ffi_type_uint16,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S9 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S9_el };

static ffi_type *af_ffi_S12_el[] = {
    &af_ffi_S3,
    &af_ffi_S9,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S12 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S12_el };

static ffi_type *af_ffi_S17_el[] = {
    &af_ffi_S12,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S17 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S17_el };

static ffi_type *af_ffi_S28_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_double,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S28 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S28_el };

static ffi_type *af_ffi_S33_el[] = {
    &af_ffi_S28,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S33 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S33_el };

static ffi_type *af_ffi_S39_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S39 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S39_el };

static ffi_type *af_ffi_S46_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint16,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S46 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S46_el };

static ffi_type *af_ffi_S47_el[] = {
    &af_ffi_S46,
    NULL
};
static ffi_type af_ffi_S47 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S47_el };

static ffi_type *af_ffi_S48_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &af_ffi_S33,
    &af_ffi_S39,
    &af_ffi_S47,
    NULL
};
static ffi_type af_ffi_S48 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S48_el };

static ffi_type *af_ffi_S53_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S53 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S53_el };

static ffi_type *af_ffi_S63_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_float,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S63 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S63_el };

static ffi_type *af_ffi_S65_el[] = {
    &af_ffi_S63,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S65 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S65_el };

static ffi_type *af_ffi_S66_el[] = {
    &ffi_type_float,
    &ffi_type_double,
    &af_ffi_S53,
    &ffi_type_sint8,
    &af_ffi_S65,
    NULL
};
static ffi_type af_ffi_S66 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S66_el };

static ffi_type *af_ffi_S72_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S72 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S72_el };

static ffi_type *af_ffi_S74_el[] = {
    &ffi_type_double,
    &ffi_type_sint8,
    &af_ffi_S72,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S74 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S74_el };

static ffi_type *af_ffi_S77_el[] = {
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S77 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S77_el };

static ffi_type *af_ffi_S80_el[] = {
    &ffi_type_float,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S80 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S80_el };

static ffi_type *af_ffi_S85_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S85 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S85_el };

static ffi_type *af_ffi_S88_el[] = {
    &ffi_type_double,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S88 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S88_el };

static ffi_type *af_ffi_S99_el[] = {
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
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S99 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S99_el };

static void af_emit_ffi_layout(void) {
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S12, af_off);
        printf("FL S12 %zu %u\n", (size_t)af_ffi_S12.size, (unsigned)af_ffi_S12.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S12.elements[af_i] != NULL) {
                printf("FO S12 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S12 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S3, af_off);
        printf("FL S3 %zu %u\n", (size_t)af_ffi_S3.size, (unsigned)af_ffi_S3.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S3.elements[af_i] != NULL) {
                printf("FO S3 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S3 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S48, af_off);
        printf("FL S48 %zu %u\n", (size_t)af_ffi_S48.size, (unsigned)af_ffi_S48.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S48.elements[af_i] != NULL) {
                printf("FO S48 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S48 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S28, af_off);
        printf("FL S28 %zu %u\n", (size_t)af_ffi_S28.size, (unsigned)af_ffi_S28.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S28.elements[af_i] != NULL) {
                printf("FO S28 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S28 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S39, af_off);
        printf("FL S39 %zu %u\n", (size_t)af_ffi_S39.size, (unsigned)af_ffi_S39.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S39.elements[af_i] != NULL) {
                printf("FO S39 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S39 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S47, af_off);
        printf("FL S47 %zu %u\n", (size_t)af_ffi_S47.size, (unsigned)af_ffi_S47.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S47.elements[af_i] != NULL) {
                printf("FO S47 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S47 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S46, af_off);
        printf("FL S46 %zu %u\n", (size_t)af_ffi_S46.size, (unsigned)af_ffi_S46.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S46.elements[af_i] != NULL) {
                printf("FO S46 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S46 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S66, af_off);
        printf("FL S66 %zu %u\n", (size_t)af_ffi_S66.size, (unsigned)af_ffi_S66.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S66.elements[af_i] != NULL) {
                printf("FO S66 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S66 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S53, af_off);
        printf("FL S53 %zu %u\n", (size_t)af_ffi_S53.size, (unsigned)af_ffi_S53.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S53.elements[af_i] != NULL) {
                printf("FO S53 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S53 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S65, af_off);
        printf("FL S65 %zu %u\n", (size_t)af_ffi_S65.size, (unsigned)af_ffi_S65.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S65.elements[af_i] != NULL) {
                printf("FO S65 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S65 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S63, af_off);
        printf("FL S63 %zu %u\n", (size_t)af_ffi_S63.size, (unsigned)af_ffi_S63.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S63.elements[af_i] != NULL) {
                printf("FO S63 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S63 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S74, af_off);
        printf("FL S74 %zu %u\n", (size_t)af_ffi_S74.size, (unsigned)af_ffi_S74.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S74.elements[af_i] != NULL) {
                printf("FO S74 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S74 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S72, af_off);
        printf("FL S72 %zu %u\n", (size_t)af_ffi_S72.size, (unsigned)af_ffi_S72.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S72.elements[af_i] != NULL) {
                printf("FO S72 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S72 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S77, af_off);
        printf("FL S77 %zu %u\n", (size_t)af_ffi_S77.size, (unsigned)af_ffi_S77.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S77.elements[af_i] != NULL) {
                printf("FO S77 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S77 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S80, af_off);
        printf("FL S80 %zu %u\n", (size_t)af_ffi_S80.size, (unsigned)af_ffi_S80.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S80.elements[af_i] != NULL) {
                printf("FO S80 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S80 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S85, af_off);
        printf("FL S85 %zu %u\n", (size_t)af_ffi_S85.size, (unsigned)af_ffi_S85.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S85.elements[af_i] != NULL) {
                printf("FO S85 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S85 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S99, af_off);
        printf("FL S99 %zu %u\n", (size_t)af_ffi_S99.size, (unsigned)af_ffi_S99.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S99.elements[af_i] != NULL) {
                printf("FO S99 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S99 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    af_R_t af_r;
    af_r.f_A90[0] = (uint64_t)((p_P2.f_S65.f_S63.f_A59[1]) + (p_P1.f_S33.f_S28.f_A25[0]));
    af_r.f_A90[1] = (uint64_t)((p_P2.f_S65.f_S63.f_L60) + (p_P3.f_S72.f_L70));
    af_r.f_A90[2] = (uint64_t)(p_P3.f_L69);
    af_r.f_A90[3] = (uint64_t)(p_P0.f_S12.f_S3.f_L0);
    af_r.f_A92[0] = (double)(p_P4);
    af_r.f_A92[1] = (double)((p_P0.f_L15) + (2));
    af_r.f_L93 = (uint64_t)(p_P9.f_A84[1]);
    af_r.f_L94 = (double)((p_P10.f_L87) + (3));
    af_r.f_A96[0] = (float)((p_P0.f_S12.f_S9.f_A6[0]) + (1));
    af_r.f_A96[1] = (float)(p_P2.f_A54[0].f_L52);
    af_r.f_A96[2] = (float)((p_P1.f_S33.f_L30) + (2));
    af_r.f_A96[3] = (float)(p_P9.f_A84[0]);
    af_r.f_A98[0] = (int32_t)((p_P0.f_S12.f_A11[2]) + (3));
    af_r.f_A98[1] = (int32_t)((p_P2.f_S65.f_S63.f_A59[1]) + (2));
    af_r.f_A98[2] = (int32_t)(p_P2.f_L49);
    af_r.f_A98[3] = (int32_t)((p_P1.f_A40[0].f_L36) + (p_P0.f_S12.f_A11[0]));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S12.f_S3.f_L0, &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S12.f_S3.f_A2[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S12.f_S3.f_A2[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_S12.f_S3.f_A2[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S12.f_S9.f_L4, &af_b, 2); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S12.f_S9.f_A6[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S12.f_S9.f_A6[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S12.f_S9.f_A6[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S12.f_S9.f_L7, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S12.f_S9.f_L8, &af_b, 2); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_S12.f_A11[0], &af_b, 8); }
    { uint64_t af_b = 0x4000000000000000ULL; memcpy(&(*dst).f_S12.f_A11[1], &af_b, 8); }
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_S12.f_A11[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_L13, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L14, &af_b, 8); }
    { uint64_t af_b = 0x0000000040200000ULL; memcpy(&(*dst).f_L15, &af_b, 4); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_L16, &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A19[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A19[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S33.f_S28.f_L20, &af_b, 2); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S33.f_S28.f_A22[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S33.f_S28.f_L23, &af_b, 2); }
    { uint64_t af_b = 0x4010000000000000ULL; memcpy(&(*dst).f_S33.f_S28.f_A25[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S33.f_S28.f_A27[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S33.f_S28.f_A27[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S33.f_L29, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S33.f_L30, &af_b, 8); }
    { uint64_t af_b = 0x0000000042800000ULL; memcpy(&(*dst).f_S33.f_L31, &af_b, 4); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S33.f_L32, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A40[0].f_A35[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A40[0].f_A35[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_A40[0].f_A35[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_A40[0].f_A35[3], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000003ULL; memcpy(&(*dst).f_A40[0].f_L36, &af_b, 2); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_A40[0].f_A38[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S47.f_S46.f_A42[0], &af_b, 8); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S47.f_S46.f_A42[1], &af_b, 8); }
    { uint64_t af_b = 0x00000000deadbeefULL; memcpy(&(*dst).f_S47.f_S46.f_A42[2], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S47.f_S46.f_A42[3], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S47.f_S46.f_A44[0], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S47.f_S46.f_L45, &af_b, 1); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x000000003f000000ULL; memcpy(&(*dst).f_L49, &af_b, 4); }
    { uint64_t af_b = 0x3ff8000000000000ULL; memcpy(&(*dst).f_L50, &af_b, 8); }
    { uint64_t af_b = 0x0000000041000000ULL; memcpy(&(*dst).f_A54[0].f_L51, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000007ULL; memcpy(&(*dst).f_A54[0].f_L52, &af_b, 1); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_L55, &af_b, 1); }
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_S65.f_S63.f_A57[0], &af_b, 8); }
    { uint64_t af_b = 0x4028400000000000ULL; memcpy(&(*dst).f_S65.f_S63.f_A57[1], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S65.f_S63.f_A59[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S65.f_S63.f_A59[1], &af_b, 1); }
    { uint64_t af_b = 0x000000000000007fULL; memcpy(&(*dst).f_S65.f_S63.f_A59[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_S65.f_S63.f_L60, &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S65.f_S63.f_A62[0], &af_b, 4); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S65.f_L64, &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x3ff0000000000000ULL; memcpy(&(*dst).f_A68[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L69, &af_b, 1); }
    { uint64_t af_b = 0x0000000000000004ULL; memcpy(&(*dst).f_S72.f_L70, &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S72.f_L71, &af_b, 4); }
    { uint64_t af_b = 0x0000000041420000ULL; memcpy(&(*dst).f_L73, &af_b, 4); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x0000000040000000ULL; memcpy(&(*dst).f_L76, &af_b, 4); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x0000000042000000ULL; memcpy(&(*dst).f_L78, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_L79, &af_b, 1); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x000000003e800000ULL; memcpy(&(*dst), &af_b, 4); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A84[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A84[1], &af_b, 8); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x4059000000000000ULL; memcpy(&(*dst).f_L86, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L87, &af_b, 2); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9, p_P10);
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
    af_arg_P7_t l_P7;
    af_arg_P8_t l_P8;
    af_arg_P9_t l_P9;
    af_arg_P10_t l_P10;
    memcpy(&l_P0, args[0], sizeof(l_P0));
    memcpy(&l_P1, args[1], sizeof(l_P1));
    memcpy(&l_P2, args[2], sizeof(l_P2));
    memcpy(&l_P3, args[3], sizeof(l_P3));
    memcpy(&l_P4, args[4], sizeof(l_P4));
    memcpy(&l_P5, args[5], sizeof(l_P5));
    memcpy(&l_P6, args[6], sizeof(l_P6));
    memcpy(&l_P7, args[7], sizeof(l_P7));
    memcpy(&l_P8, args[8], sizeof(l_P8));
    memcpy(&l_P9, args[9], sizeof(l_P9));
    memcpy(&l_P10, args[10], sizeof(l_P10));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4, l_P5, l_P6, l_P7, l_P8, l_P9, l_P10);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9, p_P10);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r3016-018\n");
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
    struct af_w_P7 { uint64_t g0; af_arg_P7_t v; uint64_t g1; };
    static struct af_w_P7 af_wc_P7, af_wl_P7, af_wp_P7;
    struct af_w_P8 { uint64_t g0; af_arg_P8_t v; uint64_t g1; };
    static struct af_w_P8 af_wc_P8, af_wl_P8, af_wp_P8;
    struct af_w_P9 { uint64_t g0; af_arg_P9_t v; uint64_t g1; };
    static struct af_w_P9 af_wc_P9, af_wl_P9, af_wp_P9;
    struct af_w_P10 { uint64_t g0; af_arg_P10_t v; uint64_t g1; };
    static struct af_w_P10 af_wc_P10, af_wl_P10, af_wp_P10;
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
    af_load_P7(&af_wc_P7.v);
    af_load_P7(&af_wl_P7.v);
    af_load_P7(&af_wp_P7.v);
    af_load_P8(&af_wc_P8.v);
    af_load_P8(&af_wl_P8.v);
    af_load_P8(&af_wp_P8.v);
    af_load_P9(&af_wc_P9.v);
    af_load_P9(&af_wl_P9.v);
    af_load_P9(&af_wp_P9.v);
    af_load_P10(&af_wc_P10.v);
    af_load_P10(&af_wl_P10.v);
    af_load_P10(&af_wp_P10.v);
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
    af_wc_P7.g0 = af_guard_magic("arg:P7:call:g0"); af_wc_P7.g1 = af_guard_magic("arg:P7:call:g1");
    af_wl_P7.g0 = af_guard_magic("arg:P7:closure:g0"); af_wl_P7.g1 = af_guard_magic("arg:P7:closure:g1");
    af_wp_P7.g0 = af_guard_magic("arg:P7:pristine:g0"); af_wp_P7.g1 = af_guard_magic("arg:P7:pristine:g1");
    af_wc_P8.g0 = af_guard_magic("arg:P8:call:g0"); af_wc_P8.g1 = af_guard_magic("arg:P8:call:g1");
    af_wl_P8.g0 = af_guard_magic("arg:P8:closure:g0"); af_wl_P8.g1 = af_guard_magic("arg:P8:closure:g1");
    af_wp_P8.g0 = af_guard_magic("arg:P8:pristine:g0"); af_wp_P8.g1 = af_guard_magic("arg:P8:pristine:g1");
    af_wc_P9.g0 = af_guard_magic("arg:P9:call:g0"); af_wc_P9.g1 = af_guard_magic("arg:P9:call:g1");
    af_wl_P9.g0 = af_guard_magic("arg:P9:closure:g0"); af_wl_P9.g1 = af_guard_magic("arg:P9:closure:g1");
    af_wp_P9.g0 = af_guard_magic("arg:P9:pristine:g0"); af_wp_P9.g1 = af_guard_magic("arg:P9:pristine:g1");
    af_wc_P10.g0 = af_guard_magic("arg:P10:call:g0"); af_wc_P10.g1 = af_guard_magic("arg:P10:call:g1");
    af_wl_P10.g0 = af_guard_magic("arg:P10:closure:g0"); af_wl_P10.g1 = af_guard_magic("arg:P10:closure:g1");
    af_wp_P10.g0 = af_guard_magic("arg:P10:pristine:g0"); af_wp_P10.g1 = af_guard_magic("arg:P10:pristine:g1");
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &af_ffi_S17;
    af_argtypes[1] = &af_ffi_S48;
    af_argtypes[2] = &af_ffi_S66;
    af_argtypes[3] = &af_ffi_S74;
    af_argtypes[4] = &ffi_type_uint64;
    af_argtypes[5] = &af_ffi_S77;
    af_argtypes[6] = &af_ffi_S80;
    af_argtypes[7] = &ffi_type_float;
    af_argtypes[8] = &ffi_type_uint16;
    af_argtypes[9] = &af_ffi_S85;
    af_argtypes[10] = &af_ffi_S88;
    af_argtypes[11] = NULL;
    ffi_type *af_rtype = &af_ffi_S99;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 11, af_rtype, af_argtypes);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=both id=cif path=ffi_prep_cif want=FFI_OK got=%d\n", (int)af_st); return 2; }
    void *af_vals[12];
    af_vals[0] = &af_wc_P0.v;
    af_vals[1] = &af_wc_P1.v;
    af_vals[2] = &af_wc_P2.v;
    af_vals[3] = &af_wc_P3.v;
    af_vals[4] = &af_wc_P4.v;
    af_vals[5] = &af_wc_P5.v;
    af_vals[6] = &af_wc_P6.v;
    af_vals[7] = &af_wc_P7.v;
    af_vals[8] = &af_wc_P8.v;
    af_vals[9] = &af_wc_P9.v;
    af_vals[10] = &af_wc_P10.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v, af_wp_P10.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v, af_wp_P10.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A90[0], 8); memcpy(&af_w, &af_exp.f_A90[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L89[0] path=RET/S99/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A90[1], 8); memcpy(&af_w, &af_exp.f_A90[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L89[1] path=RET/S99/A90[1]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A90[2], 8); memcpy(&af_w, &af_exp.f_A90[2], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L89[2] path=RET/S99/A90[2]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A90[3], 8); memcpy(&af_w, &af_exp.f_A90[3], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L89[3] path=RET/S99/A90[3]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A92[0], 8); memcpy(&af_w, &af_exp.f_A92[0], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L91[0] path=RET/S99/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A92[1], 8); memcpy(&af_w, &af_exp.f_A92[1], 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L91[1] path=RET/S99/A92[1]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L93, 8); memcpy(&af_w, &af_exp.f_L93, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L93 path=RET/S99/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L94, 8); memcpy(&af_w, &af_exp.f_L94, 8); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L94 path=RET/S99/L94 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A96[0], 4); memcpy(&af_w, &af_exp.f_A96[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L95[0] path=RET/S99/A96[0]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A96[1], 4); memcpy(&af_w, &af_exp.f_A96[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L95[1] path=RET/S99/A96[1]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A96[2], 4); memcpy(&af_w, &af_exp.f_A96[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L95[2] path=RET/S99/A96[2]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A96[3], 4); memcpy(&af_w, &af_exp.f_A96[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L95[3] path=RET/S99/A96[3]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A98[0], 4); memcpy(&af_w, &af_exp.f_A98[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L97[0] path=RET/S99/A98[0]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A98[1], 4); memcpy(&af_w, &af_exp.f_A98[1], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L97[1] path=RET/S99/A98[1]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A98[2], 4); memcpy(&af_w, &af_exp.f_A98[2], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L97[2] path=RET/S99/A98[2]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A98[3], 4); memcpy(&af_w, &af_exp.f_A98[3], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L97[3] path=RET/S99/A98[3]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    af_check_guard(af_wp_P7.g0, af_guard_magic("arg:P7:pristine:g0"), "direct", "arg:P7:pristine:g0", &n_direct);
    af_check_guard(af_wp_P7.g1, af_guard_magic("arg:P7:pristine:g1"), "direct", "arg:P7:pristine:g1", &n_direct);
    af_check_guard(af_wp_P8.g0, af_guard_magic("arg:P8:pristine:g0"), "direct", "arg:P8:pristine:g0", &n_direct);
    af_check_guard(af_wp_P8.g1, af_guard_magic("arg:P8:pristine:g1"), "direct", "arg:P8:pristine:g1", &n_direct);
    af_check_guard(af_wp_P9.g0, af_guard_magic("arg:P9:pristine:g0"), "direct", "arg:P9:pristine:g0", &n_direct);
    af_check_guard(af_wp_P9.g1, af_guard_magic("arg:P9:pristine:g1"), "direct", "arg:P9:pristine:g1", &n_direct);
    af_check_guard(af_wp_P10.g0, af_guard_magic("arg:P10:pristine:g0"), "direct", "arg:P10:pristine:g0", &n_direct);
    af_check_guard(af_wp_P10.g1, af_guard_magic("arg:P10:pristine:g1"), "direct", "arg:P10:pristine:g1", &n_direct);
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
    af_check_guard(af_wc_P7.g0, af_guard_magic("arg:P7:call:g0"), "call", "arg:P7:call:g0", &n_call);
    af_check_guard(af_wc_P7.g1, af_guard_magic("arg:P7:call:g1"), "call", "arg:P7:call:g1", &n_call);
    af_check_guard(af_wc_P8.g0, af_guard_magic("arg:P8:call:g0"), "call", "arg:P8:call:g0", &n_call);
    af_check_guard(af_wc_P8.g1, af_guard_magic("arg:P8:call:g1"), "call", "arg:P8:call:g1", &n_call);
    af_check_guard(af_wc_P9.g0, af_guard_magic("arg:P9:call:g0"), "call", "arg:P9:call:g0", &n_call);
    af_check_guard(af_wc_P9.g1, af_guard_magic("arg:P9:call:g1"), "call", "arg:P9:call:g1", &n_call);
    af_check_guard(af_wc_P10.g0, af_guard_magic("arg:P10:call:g0"), "call", "arg:P10:call:g0", &n_call);
    af_check_guard(af_wc_P10.g1, af_guard_magic("arg:P10:call:g1"), "call", "arg:P10:call:g1", &n_call);
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S3.f_L0, 8); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S3.f_L0, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/S17/S12/S3/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S3.f_A2[0], 1); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S3.f_A2[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=P0/S17/S12/S3/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S3.f_A2[1], 1); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S3.f_A2[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[1] path=P0/S17/S12/S3/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S3.f_A2[2], 1); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S3.f_A2[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[2] path=P0/S17/S12/S3/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_L4, 2); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S9.f_L4, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P0/S17/S12/S9/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_A6[0], 1); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S9.f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=P0/S17/S12/S9/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_A6[1], 1); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S9.f_A6[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=P0/S17/S12/S9/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_A6[2], 1); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S9.f_A6[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2] path=P0/S17/S12/S9/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_L7, 1); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S9.f_L7, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=P0/S17/S12/S9/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_L8, 2); memcpy(&af_w, &af_wc_P0.v.f_S12.f_S9.f_L8, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P0/S17/S12/S9/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_A11[0], 8); memcpy(&af_w, &af_wc_P0.v.f_S12.f_A11[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0] path=P0/S17/S12/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_A11[1], 8); memcpy(&af_w, &af_wc_P0.v.f_S12.f_A11[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1] path=P0/S17/S12/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_A11[2], 8); memcpy(&af_w, &af_wc_P0.v.f_S12.f_A11[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2] path=P0/S17/S12/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L13, 8); memcpy(&af_w, &af_wc_P0.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=P0/S17/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L14, 8); memcpy(&af_w, &af_wc_P0.v.f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P0/S17/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L15, 4); memcpy(&af_w, &af_wc_P0.v.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=P0/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L16, 8); memcpy(&af_w, &af_wc_P0.v.f_L16, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=P0/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A19[0], 8); memcpy(&af_w, &af_wc_P1.v.f_A19[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=P1/S48/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A19[1], 8); memcpy(&af_w, &af_wc_P1.v.f_A19[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[1] path=P1/S48/A19[1]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_L20, 2); memcpy(&af_w, &af_wc_P1.v.f_S33.f_S28.f_L20, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=P1/S48/S33/S28/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_A22[0], 8); memcpy(&af_w, &af_wc_P1.v.f_S33.f_S28.f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0] path=P1/S48/S33/S28/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_L23, 2); memcpy(&af_w, &af_wc_P1.v.f_S33.f_S28.f_L23, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=P1/S48/S33/S28/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_A25[0], 8); memcpy(&af_w, &af_wc_P1.v.f_S33.f_S28.f_A25[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0] path=P1/S48/S33/S28/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_A27[0], 4); memcpy(&af_w, &af_wc_P1.v.f_S33.f_S28.f_A27[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=P1/S48/S33/S28/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_A27[1], 4); memcpy(&af_w, &af_wc_P1.v.f_S33.f_S28.f_A27[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[1] path=P1/S48/S33/S28/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_L29, 8); memcpy(&af_w, &af_wc_P1.v.f_S33.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P1/S48/S33/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_L30, 8); memcpy(&af_w, &af_wc_P1.v.f_S33.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=P1/S48/S33/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_L31, 4); memcpy(&af_w, &af_wc_P1.v.f_S33.f_L31, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=P1/S48/S33/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_L32, 8); memcpy(&af_w, &af_wc_P1.v.f_S33.f_L32, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P1/S48/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A35[0], 2); memcpy(&af_w, &af_wc_P1.v.f_A40[0].f_A35[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][0] path=P1/S48/A40[0]/S39/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A35[1], 2); memcpy(&af_w, &af_wc_P1.v.f_A40[0].f_A35[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][1] path=P1/S48/A40[0]/S39/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A35[2], 2); memcpy(&af_w, &af_wc_P1.v.f_A40[0].f_A35[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][2] path=P1/S48/A40[0]/S39/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A35[3], 2); memcpy(&af_w, &af_wc_P1.v.f_A40[0].f_A35[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][3] path=P1/S48/A40[0]/S39/A35[3]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_L36, 2); memcpy(&af_w, &af_wc_P1.v.f_A40[0].f_L36, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=P1/S48/A40[0]/S39/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A38[0], 4); memcpy(&af_w, &af_wc_P1.v.f_A40[0].f_A38[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0][0] path=P1/S48/A40[0]/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A42[0], 8); memcpy(&af_w, &af_wc_P1.v.f_S47.f_S46.f_A42[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[0] path=P1/S48/S47/S46/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A42[1], 8); memcpy(&af_w, &af_wc_P1.v.f_S47.f_S46.f_A42[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[1] path=P1/S48/S47/S46/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A42[2], 8); memcpy(&af_w, &af_wc_P1.v.f_S47.f_S46.f_A42[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[2] path=P1/S48/S47/S46/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A42[3], 8); memcpy(&af_w, &af_wc_P1.v.f_S47.f_S46.f_A42[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[3] path=P1/S48/S47/S46/A42[3]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A44[0], 2); memcpy(&af_w, &af_wc_P1.v.f_S47.f_S46.f_A44[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=P1/S48/S47/S46/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_L45, 1); memcpy(&af_w, &af_wc_P1.v.f_S47.f_S46.f_L45, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=P1/S48/S47/S46/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L49, 4); memcpy(&af_w, &af_wc_P2.v.f_L49, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=P2/S66/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L50, 8); memcpy(&af_w, &af_wc_P2.v.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=P2/S66/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A54[0].f_L51, 4); memcpy(&af_w, &af_wc_P2.v.f_A54[0].f_L51, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0] path=P2/S66/A54[0]/S53/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A54[0].f_L52, 1); memcpy(&af_w, &af_wc_P2.v.f_A54[0].f_L52, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0] path=P2/S66/A54[0]/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L55, 1); memcpy(&af_w, &af_wc_P2.v.f_L55, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55 path=P2/S66/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A57[0], 8); memcpy(&af_w, &af_wc_P2.v.f_S65.f_S63.f_A57[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[0] path=P2/S66/S65/S63/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A57[1], 8); memcpy(&af_w, &af_wc_P2.v.f_S65.f_S63.f_A57[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[1] path=P2/S66/S65/S63/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A59[0], 1); memcpy(&af_w, &af_wc_P2.v.f_S65.f_S63.f_A59[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[0] path=P2/S66/S65/S63/A59[0]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A59[1], 1); memcpy(&af_w, &af_wc_P2.v.f_S65.f_S63.f_A59[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[1] path=P2/S66/S65/S63/A59[1]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A59[2], 1); memcpy(&af_w, &af_wc_P2.v.f_S65.f_S63.f_A59[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[2] path=P2/S66/S65/S63/A59[2]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_L60, 4); memcpy(&af_w, &af_wc_P2.v.f_S65.f_S63.f_L60, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=P2/S66/S65/S63/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A62[0], 4); memcpy(&af_w, &af_wc_P2.v.f_S65.f_S63.f_A62[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0] path=P2/S66/S65/S63/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_L64, 4); memcpy(&af_w, &af_wc_P2.v.f_S65.f_L64, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L64 path=P2/S66/S65/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A68[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A68[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67[0] path=P3/S74/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L69, 1); memcpy(&af_w, &af_wc_P3.v.f_L69, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=P3/S74/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S72.f_L70, 4); memcpy(&af_w, &af_wc_P3.v.f_S72.f_L70, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L70 path=P3/S74/S72/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S72.f_L71, 4); memcpy(&af_w, &af_wc_P3.v.f_S72.f_L71, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71 path=P3/S74/S72/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L73, 4); memcpy(&af_w, &af_wc_P3.v.f_L73, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73 path=P3/S74/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 8); memcpy(&af_w, &af_wc_P4.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75 path=P4/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L76, 4); memcpy(&af_w, &af_wc_P5.v.f_L76, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76 path=P5/S77/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L78, 4); memcpy(&af_w, &af_wc_P6.v.f_L78, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L78 path=P6/S80/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L79, 1); memcpy(&af_w, &af_wc_P6.v.f_L79, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L79 path=P6/S80/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 4); memcpy(&af_w, &af_wc_P7.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L81 path=P7/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 2); memcpy(&af_w, &af_wc_P8.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L82 path=P8/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A84[0], 8); memcpy(&af_w, &af_wc_P9.v.f_A84[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L83[0] path=P9/S85/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A84[1], 8); memcpy(&af_w, &af_wc_P9.v.f_A84[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L83[1] path=P9/S85/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L86, 8); memcpy(&af_w, &af_wc_P10.v.f_L86, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L86 path=P10/S88/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L87, 2); memcpy(&af_w, &af_wc_P10.v.f_L87, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L87 path=P10/S88/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S3.f_L0, 8); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S3.f_L0, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/S17/S12/S3/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S3.f_A2[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S3.f_A2[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[0] path=preserve:P0/S17/S12/S3/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S3.f_A2[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S3.f_A2[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[1] path=preserve:P0/S17/S12/S3/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S3.f_A2[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S3.f_A2[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1[2] path=preserve:P0/S17/S12/S3/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S9.f_L4, 2); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_L4, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P0/S17/S12/S9/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S9.f_A6[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_A6[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[0] path=preserve:P0/S17/S12/S9/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S9.f_A6[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_A6[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[1] path=preserve:P0/S17/S12/S9/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S9.f_A6[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_A6[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5[2] path=preserve:P0/S17/S12/S9/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S9.f_L7, 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_L7, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L7 path=preserve:P0/S17/S12/S9/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_S9.f_L8, 2); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_L8, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P0/S17/S12/S9/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_A11[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S12.f_A11[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[0] path=preserve:P0/S17/S12/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_A11[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S12.f_A11[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[1] path=preserve:P0/S17/S12/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_S12.f_A11[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S12.f_A11[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L10[2] path=preserve:P0/S17/S12/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L13, 8); memcpy(&af_w, &af_wp_P0.v.f_L13, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L13 path=preserve:P0/S17/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L14, 8); memcpy(&af_w, &af_wp_P0.v.f_L14, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P0/S17/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L15, 4); memcpy(&af_w, &af_wp_P0.v.f_L15, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L15 path=preserve:P0/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v.f_L16, 8); memcpy(&af_w, &af_wp_P0.v.f_L16, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16 path=preserve:P0/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A19[0], 8); memcpy(&af_w, &af_wp_P1.v.f_A19[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[0] path=preserve:P1/S48/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A19[1], 8); memcpy(&af_w, &af_wp_P1.v.f_A19[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L18[1] path=preserve:P1/S48/A19[1]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_S28.f_L20, 2); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_L20, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=preserve:P1/S48/S33/S28/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_S28.f_A22[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_A22[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L21[0] path=preserve:P1/S48/S33/S28/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_S28.f_L23, 2); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_L23, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23 path=preserve:P1/S48/S33/S28/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_S28.f_A25[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_A25[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L24[0] path=preserve:P1/S48/S33/S28/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_S28.f_A27[0], 4); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_A27[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[0] path=preserve:P1/S48/S33/S28/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_S28.f_A27[1], 4); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_A27[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L26[1] path=preserve:P1/S48/S33/S28/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_L29, 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_L29, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P1/S48/S33/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_L30, 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=preserve:P1/S48/S33/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_L31, 4); memcpy(&af_w, &af_wp_P1.v.f_S33.f_L31, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=preserve:P1/S48/S33/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S33.f_L32, 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_L32, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P1/S48/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A40[0].f_A35[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A35[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][0] path=preserve:P1/S48/A40[0]/S39/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A40[0].f_A35[1], 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A35[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][1] path=preserve:P1/S48/A40[0]/S39/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A40[0].f_A35[2], 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A35[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][2] path=preserve:P1/S48/A40[0]/S39/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A40[0].f_A35[3], 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A35[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0][3] path=preserve:P1/S48/A40[0]/S39/A35[3]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A40[0].f_L36, 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_L36, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L36[0] path=preserve:P1/S48/A40[0]/S39/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_A40[0].f_A38[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A38[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37[0][0] path=preserve:P1/S48/A40[0]/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S47.f_S46.f_A42[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A42[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[0] path=preserve:P1/S48/S47/S46/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S47.f_S46.f_A42[1], 8); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A42[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[1] path=preserve:P1/S48/S47/S46/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S47.f_S46.f_A42[2], 8); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A42[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[2] path=preserve:P1/S48/S47/S46/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S47.f_S46.f_A42[3], 8); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A42[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L41[3] path=preserve:P1/S48/S47/S46/A42[3]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S47.f_S46.f_A44[0], 2); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A44[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L43[0] path=preserve:P1/S48/S47/S46/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v.f_S47.f_S46.f_L45, 1); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_L45, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=preserve:P1/S48/S47/S46/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L49, 4); memcpy(&af_w, &af_wp_P2.v.f_L49, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49 path=preserve:P2/S66/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L50, 8); memcpy(&af_w, &af_wp_P2.v.f_L50, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L50 path=preserve:P2/S66/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A54[0].f_L51, 4); memcpy(&af_w, &af_wp_P2.v.f_A54[0].f_L51, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L51[0] path=preserve:P2/S66/A54[0]/S53/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A54[0].f_L52, 1); memcpy(&af_w, &af_wp_P2.v.f_A54[0].f_L52, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0] path=preserve:P2/S66/A54[0]/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L55, 1); memcpy(&af_w, &af_wp_P2.v.f_L55, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L55 path=preserve:P2/S66/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S65.f_S63.f_A57[0], 8); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A57[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[0] path=preserve:P2/S66/S65/S63/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S65.f_S63.f_A57[1], 8); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A57[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L56[1] path=preserve:P2/S66/S65/S63/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S65.f_S63.f_A59[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A59[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[0] path=preserve:P2/S66/S65/S63/A59[0]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S65.f_S63.f_A59[1], 1); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A59[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[1] path=preserve:P2/S66/S65/S63/A59[1]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S65.f_S63.f_A59[2], 1); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A59[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58[2] path=preserve:P2/S66/S65/S63/A59[2]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S65.f_S63.f_L60, 4); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_L60, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=preserve:P2/S66/S65/S63/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S65.f_S63.f_A62[0], 4); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A62[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61[0] path=preserve:P2/S66/S65/S63/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S65.f_L64, 4); memcpy(&af_w, &af_wp_P2.v.f_S65.f_L64, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L64 path=preserve:P2/S66/S65/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A68[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A68[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67[0] path=preserve:P3/S74/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L69, 1); memcpy(&af_w, &af_wp_P3.v.f_L69, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69 path=preserve:P3/S74/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S72.f_L70, 4); memcpy(&af_w, &af_wp_P3.v.f_S72.f_L70, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L70 path=preserve:P3/S74/S72/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_S72.f_L71, 4); memcpy(&af_w, &af_wp_P3.v.f_S72.f_L71, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71 path=preserve:P3/S74/S72/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_L73, 4); memcpy(&af_w, &af_wp_P3.v.f_L73, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73 path=preserve:P3/S74/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 8); memcpy(&af_w, &af_wp_P4.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75 path=preserve:P4/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L76, 4); memcpy(&af_w, &af_wp_P5.v.f_L76, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76 path=preserve:P5/S77/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L78, 4); memcpy(&af_w, &af_wp_P6.v.f_L78, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L78 path=preserve:P6/S80/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L79, 1); memcpy(&af_w, &af_wp_P6.v.f_L79, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L79 path=preserve:P6/S80/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 4); memcpy(&af_w, &af_wp_P7.v, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L81 path=preserve:P7/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v, 2); memcpy(&af_w, &af_wp_P8.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L82 path=preserve:P8/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A84[0], 8); memcpy(&af_w, &af_wp_P9.v.f_A84[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L83[0] path=preserve:P9/S85/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_A84[1], 8); memcpy(&af_w, &af_wp_P9.v.f_A84[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L83[1] path=preserve:P9/S85/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L86, 8); memcpy(&af_w, &af_wp_P10.v.f_L86, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L86 path=preserve:P10/S88/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_L87, 2); memcpy(&af_w, &af_wp_P10.v.f_L87, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L87 path=preserve:P10/S88/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[0], 8); memcpy(&af_w, &af_exp.f_A90[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L89[0] path=RET/S99/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[1], 8); memcpy(&af_w, &af_exp.f_A90[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L89[1] path=RET/S99/A90[1]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[2], 8); memcpy(&af_w, &af_exp.f_A90[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L89[2] path=RET/S99/A90[2]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[3], 8); memcpy(&af_w, &af_exp.f_A90[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L89[3] path=RET/S99/A90[3]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[0], 8); memcpy(&af_w, &af_exp.f_A92[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L91[0] path=RET/S99/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[1], 8); memcpy(&af_w, &af_exp.f_A92[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L91[1] path=RET/S99/A92[1]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L93, 8); memcpy(&af_w, &af_exp.f_L93, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L93 path=RET/S99/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L94, 8); memcpy(&af_w, &af_exp.f_L94, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L94 path=RET/S99/L94 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A96[0], 4); memcpy(&af_w, &af_exp.f_A96[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L95[0] path=RET/S99/A96[0]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A96[1], 4); memcpy(&af_w, &af_exp.f_A96[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L95[1] path=RET/S99/A96[1]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A96[2], 4); memcpy(&af_w, &af_exp.f_A96[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L95[2] path=RET/S99/A96[2]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A96[3], 4); memcpy(&af_w, &af_exp.f_A96[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L95[3] path=RET/S99/A96[3]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[0], 4); memcpy(&af_w, &af_exp.f_A98[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L97[0] path=RET/S99/A98[0]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[1], 4); memcpy(&af_w, &af_exp.f_A98[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L97[1] path=RET/S99/A98[1]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[2], 4); memcpy(&af_w, &af_exp.f_A98[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L97[2] path=RET/S99/A98[2]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[3], 4); memcpy(&af_w, &af_exp.f_A98[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L97[3] path=RET/S99/A98[3]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v, af_wl_P5.v, af_wl_P6.v, af_wl_P7.v, af_wl_P8.v, af_wl_P9.v, af_wl_P10.v);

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
    af_check_guard(af_wl_P7.g0, af_guard_magic("arg:P7:closure:g0"), "closure", "arg:P7:closure:g0", &n_clo);
    af_check_guard(af_wl_P7.g1, af_guard_magic("arg:P7:closure:g1"), "closure", "arg:P7:closure:g1", &n_clo);
    af_check_guard(af_wl_P8.g0, af_guard_magic("arg:P8:closure:g0"), "closure", "arg:P8:closure:g0", &n_clo);
    af_check_guard(af_wl_P8.g1, af_guard_magic("arg:P8:closure:g1"), "closure", "arg:P8:closure:g1", &n_clo);
    af_check_guard(af_wl_P9.g0, af_guard_magic("arg:P9:closure:g0"), "closure", "arg:P9:closure:g0", &n_clo);
    af_check_guard(af_wl_P9.g1, af_guard_magic("arg:P9:closure:g1"), "closure", "arg:P9:closure:g1", &n_clo);
    af_check_guard(af_wl_P10.g0, af_guard_magic("arg:P10:closure:g0"), "closure", "arg:P10:closure:g0", &n_clo);
    af_check_guard(af_wl_P10.g1, af_guard_magic("arg:P10:closure:g1"), "closure", "arg:P10:closure:g1", &n_clo);
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S3.f_L0, 8); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S3.f_L0, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/S17/S12/S3/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S3.f_A2[0], 1); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S3.f_A2[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=P0/S17/S12/S3/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S3.f_A2[1], 1); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S3.f_A2[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[1] path=P0/S17/S12/S3/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S3.f_A2[2], 1); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S3.f_A2[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[2] path=P0/S17/S12/S3/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_L4, 2); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S9.f_L4, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P0/S17/S12/S9/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_A6[0], 1); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S9.f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=P0/S17/S12/S9/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_A6[1], 1); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S9.f_A6[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=P0/S17/S12/S9/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_A6[2], 1); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S9.f_A6[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2] path=P0/S17/S12/S9/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_L7, 1); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S9.f_L7, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=P0/S17/S12/S9/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_S9.f_L8, 2); memcpy(&af_w, &af_wl_P0.v.f_S12.f_S9.f_L8, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P0/S17/S12/S9/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_A11[0], 8); memcpy(&af_w, &af_wl_P0.v.f_S12.f_A11[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0] path=P0/S17/S12/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_A11[1], 8); memcpy(&af_w, &af_wl_P0.v.f_S12.f_A11[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1] path=P0/S17/S12/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_S12.f_A11[2], 8); memcpy(&af_w, &af_wl_P0.v.f_S12.f_A11[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2] path=P0/S17/S12/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L13, 8); memcpy(&af_w, &af_wl_P0.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=P0/S17/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L14, 8); memcpy(&af_w, &af_wl_P0.v.f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P0/S17/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L15, 4); memcpy(&af_w, &af_wl_P0.v.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=P0/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0.f_L16, 8); memcpy(&af_w, &af_wl_P0.v.f_L16, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=P0/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A19[0], 8); memcpy(&af_w, &af_wl_P1.v.f_A19[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=P1/S48/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A19[1], 8); memcpy(&af_w, &af_wl_P1.v.f_A19[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[1] path=P1/S48/A19[1]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_L20, 2); memcpy(&af_w, &af_wl_P1.v.f_S33.f_S28.f_L20, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=P1/S48/S33/S28/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_A22[0], 8); memcpy(&af_w, &af_wl_P1.v.f_S33.f_S28.f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0] path=P1/S48/S33/S28/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_L23, 2); memcpy(&af_w, &af_wl_P1.v.f_S33.f_S28.f_L23, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=P1/S48/S33/S28/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_A25[0], 8); memcpy(&af_w, &af_wl_P1.v.f_S33.f_S28.f_A25[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0] path=P1/S48/S33/S28/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_A27[0], 4); memcpy(&af_w, &af_wl_P1.v.f_S33.f_S28.f_A27[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=P1/S48/S33/S28/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_S28.f_A27[1], 4); memcpy(&af_w, &af_wl_P1.v.f_S33.f_S28.f_A27[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[1] path=P1/S48/S33/S28/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_L29, 8); memcpy(&af_w, &af_wl_P1.v.f_S33.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P1/S48/S33/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_L30, 8); memcpy(&af_w, &af_wl_P1.v.f_S33.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=P1/S48/S33/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_L31, 4); memcpy(&af_w, &af_wl_P1.v.f_S33.f_L31, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=P1/S48/S33/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S33.f_L32, 8); memcpy(&af_w, &af_wl_P1.v.f_S33.f_L32, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P1/S48/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A35[0], 2); memcpy(&af_w, &af_wl_P1.v.f_A40[0].f_A35[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][0] path=P1/S48/A40[0]/S39/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A35[1], 2); memcpy(&af_w, &af_wl_P1.v.f_A40[0].f_A35[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][1] path=P1/S48/A40[0]/S39/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A35[2], 2); memcpy(&af_w, &af_wl_P1.v.f_A40[0].f_A35[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][2] path=P1/S48/A40[0]/S39/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A35[3], 2); memcpy(&af_w, &af_wl_P1.v.f_A40[0].f_A35[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][3] path=P1/S48/A40[0]/S39/A35[3]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_L36, 2); memcpy(&af_w, &af_wl_P1.v.f_A40[0].f_L36, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=P1/S48/A40[0]/S39/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_A40[0].f_A38[0], 4); memcpy(&af_w, &af_wl_P1.v.f_A40[0].f_A38[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0][0] path=P1/S48/A40[0]/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A42[0], 8); memcpy(&af_w, &af_wl_P1.v.f_S47.f_S46.f_A42[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[0] path=P1/S48/S47/S46/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A42[1], 8); memcpy(&af_w, &af_wl_P1.v.f_S47.f_S46.f_A42[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[1] path=P1/S48/S47/S46/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A42[2], 8); memcpy(&af_w, &af_wl_P1.v.f_S47.f_S46.f_A42[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[2] path=P1/S48/S47/S46/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A42[3], 8); memcpy(&af_w, &af_wl_P1.v.f_S47.f_S46.f_A42[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[3] path=P1/S48/S47/S46/A42[3]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_A44[0], 2); memcpy(&af_w, &af_wl_P1.v.f_S47.f_S46.f_A44[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=P1/S48/S47/S46/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1.f_S47.f_S46.f_L45, 1); memcpy(&af_w, &af_wl_P1.v.f_S47.f_S46.f_L45, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=P1/S48/S47/S46/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L49, 4); memcpy(&af_w, &af_wl_P2.v.f_L49, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=P2/S66/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L50, 8); memcpy(&af_w, &af_wl_P2.v.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=P2/S66/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A54[0].f_L51, 4); memcpy(&af_w, &af_wl_P2.v.f_A54[0].f_L51, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0] path=P2/S66/A54[0]/S53/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A54[0].f_L52, 1); memcpy(&af_w, &af_wl_P2.v.f_A54[0].f_L52, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0] path=P2/S66/A54[0]/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L55, 1); memcpy(&af_w, &af_wl_P2.v.f_L55, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55 path=P2/S66/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A57[0], 8); memcpy(&af_w, &af_wl_P2.v.f_S65.f_S63.f_A57[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[0] path=P2/S66/S65/S63/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A57[1], 8); memcpy(&af_w, &af_wl_P2.v.f_S65.f_S63.f_A57[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[1] path=P2/S66/S65/S63/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A59[0], 1); memcpy(&af_w, &af_wl_P2.v.f_S65.f_S63.f_A59[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[0] path=P2/S66/S65/S63/A59[0]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A59[1], 1); memcpy(&af_w, &af_wl_P2.v.f_S65.f_S63.f_A59[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[1] path=P2/S66/S65/S63/A59[1]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A59[2], 1); memcpy(&af_w, &af_wl_P2.v.f_S65.f_S63.f_A59[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[2] path=P2/S66/S65/S63/A59[2]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_L60, 4); memcpy(&af_w, &af_wl_P2.v.f_S65.f_S63.f_L60, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=P2/S66/S65/S63/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_S63.f_A62[0], 4); memcpy(&af_w, &af_wl_P2.v.f_S65.f_S63.f_A62[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0] path=P2/S66/S65/S63/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S65.f_L64, 4); memcpy(&af_w, &af_wl_P2.v.f_S65.f_L64, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L64 path=P2/S66/S65/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A68[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A68[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67[0] path=P3/S74/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L69, 1); memcpy(&af_w, &af_wl_P3.v.f_L69, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=P3/S74/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S72.f_L70, 4); memcpy(&af_w, &af_wl_P3.v.f_S72.f_L70, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L70 path=P3/S74/S72/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_S72.f_L71, 4); memcpy(&af_w, &af_wl_P3.v.f_S72.f_L71, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71 path=P3/S74/S72/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_L73, 4); memcpy(&af_w, &af_wl_P3.v.f_L73, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73 path=P3/S74/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 8); memcpy(&af_w, &af_wl_P4.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75 path=P4/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L76, 4); memcpy(&af_w, &af_wl_P5.v.f_L76, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76 path=P5/S77/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L78, 4); memcpy(&af_w, &af_wl_P6.v.f_L78, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L78 path=P6/S80/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L79, 1); memcpy(&af_w, &af_wl_P6.v.f_L79, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L79 path=P6/S80/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 4); memcpy(&af_w, &af_wl_P7.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L81 path=P7/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8, 2); memcpy(&af_w, &af_wl_P8.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L82 path=P8/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A84[0], 8); memcpy(&af_w, &af_wl_P9.v.f_A84[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L83[0] path=P9/S85/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_A84[1], 8); memcpy(&af_w, &af_wl_P9.v.f_A84[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L83[1] path=P9/S85/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L86, 8); memcpy(&af_w, &af_wl_P10.v.f_L86, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L86 path=P10/S88/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_L87, 2); memcpy(&af_w, &af_wl_P10.v.f_L87, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L87 path=P10/S88/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S3.f_L0, 8); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S3.f_L0, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/S17/S12/S3/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S3.f_A2[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S3.f_A2[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[0] path=preserve-closure:P0/S17/S12/S3/A2[0]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S3.f_A2[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S3.f_A2[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[1] path=preserve-closure:P0/S17/S12/S3/A2[1]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S3.f_A2[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S3.f_A2[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1[2] path=preserve-closure:P0/S17/S12/S3/A2[2]/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S9.f_L4, 2); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_L4, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P0/S17/S12/S9/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S9.f_A6[0], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_A6[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[0] path=preserve-closure:P0/S17/S12/S9/A6[0]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S9.f_A6[1], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_A6[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[1] path=preserve-closure:P0/S17/S12/S9/A6[1]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S9.f_A6[2], 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_A6[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5[2] path=preserve-closure:P0/S17/S12/S9/A6[2]/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S9.f_L7, 1); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_L7, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L7 path=preserve-closure:P0/S17/S12/S9/L7 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_S9.f_L8, 2); memcpy(&af_w, &af_wp_P0.v.f_S12.f_S9.f_L8, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P0/S17/S12/S9/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_A11[0], 8); memcpy(&af_w, &af_wp_P0.v.f_S12.f_A11[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[0] path=preserve-closure:P0/S17/S12/A11[0]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_A11[1], 8); memcpy(&af_w, &af_wp_P0.v.f_S12.f_A11[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[1] path=preserve-closure:P0/S17/S12/A11[1]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_S12.f_A11[2], 8); memcpy(&af_w, &af_wp_P0.v.f_S12.f_A11[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L10[2] path=preserve-closure:P0/S17/S12/A11[2]/L10 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L13, 8); memcpy(&af_w, &af_wp_P0.v.f_L13, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L13 path=preserve-closure:P0/S17/L13 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L14, 8); memcpy(&af_w, &af_wp_P0.v.f_L14, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P0/S17/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L15, 4); memcpy(&af_w, &af_wp_P0.v.f_L15, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L15 path=preserve-closure:P0/S17/L15 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v.f_L16, 8); memcpy(&af_w, &af_wp_P0.v.f_L16, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16 path=preserve-closure:P0/S17/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A19[0], 8); memcpy(&af_w, &af_wp_P1.v.f_A19[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[0] path=preserve-closure:P1/S48/A19[0]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A19[1], 8); memcpy(&af_w, &af_wp_P1.v.f_A19[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L18[1] path=preserve-closure:P1/S48/A19[1]/L18 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_S28.f_L20, 2); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_L20, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=preserve-closure:P1/S48/S33/S28/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_S28.f_A22[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_A22[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L21[0] path=preserve-closure:P1/S48/S33/S28/A22[0]/L21 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_S28.f_L23, 2); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_L23, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23 path=preserve-closure:P1/S48/S33/S28/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_S28.f_A25[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_A25[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L24[0] path=preserve-closure:P1/S48/S33/S28/A25[0]/L24 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_S28.f_A27[0], 4); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_A27[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[0] path=preserve-closure:P1/S48/S33/S28/A27[0]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_S28.f_A27[1], 4); memcpy(&af_w, &af_wp_P1.v.f_S33.f_S28.f_A27[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L26[1] path=preserve-closure:P1/S48/S33/S28/A27[1]/L26 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_L29, 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_L29, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P1/S48/S33/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_L30, 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=preserve-closure:P1/S48/S33/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_L31, 4); memcpy(&af_w, &af_wp_P1.v.f_S33.f_L31, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=preserve-closure:P1/S48/S33/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S33.f_L32, 8); memcpy(&af_w, &af_wp_P1.v.f_S33.f_L32, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P1/S48/S33/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A40[0].f_A35[0], 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A35[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][0] path=preserve-closure:P1/S48/A40[0]/S39/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A40[0].f_A35[1], 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A35[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][1] path=preserve-closure:P1/S48/A40[0]/S39/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A40[0].f_A35[2], 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A35[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][2] path=preserve-closure:P1/S48/A40[0]/S39/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A40[0].f_A35[3], 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A35[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0][3] path=preserve-closure:P1/S48/A40[0]/S39/A35[3]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A40[0].f_L36, 2); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_L36, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L36[0] path=preserve-closure:P1/S48/A40[0]/S39/L36 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_A40[0].f_A38[0], 4); memcpy(&af_w, &af_wp_P1.v.f_A40[0].f_A38[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37[0][0] path=preserve-closure:P1/S48/A40[0]/S39/A38[0]/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S47.f_S46.f_A42[0], 8); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A42[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[0] path=preserve-closure:P1/S48/S47/S46/A42[0]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S47.f_S46.f_A42[1], 8); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A42[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[1] path=preserve-closure:P1/S48/S47/S46/A42[1]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S47.f_S46.f_A42[2], 8); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A42[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[2] path=preserve-closure:P1/S48/S47/S46/A42[2]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S47.f_S46.f_A42[3], 8); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A42[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L41[3] path=preserve-closure:P1/S48/S47/S46/A42[3]/L41 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S47.f_S46.f_A44[0], 2); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_A44[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L43[0] path=preserve-closure:P1/S48/S47/S46/A44[0]/L43 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v.f_S47.f_S46.f_L45, 1); memcpy(&af_w, &af_wp_P1.v.f_S47.f_S46.f_L45, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=preserve-closure:P1/S48/S47/S46/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L49, 4); memcpy(&af_w, &af_wp_P2.v.f_L49, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49 path=preserve-closure:P2/S66/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L50, 8); memcpy(&af_w, &af_wp_P2.v.f_L50, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L50 path=preserve-closure:P2/S66/L50 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A54[0].f_L51, 4); memcpy(&af_w, &af_wp_P2.v.f_A54[0].f_L51, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L51[0] path=preserve-closure:P2/S66/A54[0]/S53/L51 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A54[0].f_L52, 1); memcpy(&af_w, &af_wp_P2.v.f_A54[0].f_L52, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0] path=preserve-closure:P2/S66/A54[0]/S53/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L55, 1); memcpy(&af_w, &af_wp_P2.v.f_L55, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L55 path=preserve-closure:P2/S66/L55 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S65.f_S63.f_A57[0], 8); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A57[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[0] path=preserve-closure:P2/S66/S65/S63/A57[0]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S65.f_S63.f_A57[1], 8); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A57[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L56[1] path=preserve-closure:P2/S66/S65/S63/A57[1]/L56 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S65.f_S63.f_A59[0], 1); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A59[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[0] path=preserve-closure:P2/S66/S65/S63/A59[0]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S65.f_S63.f_A59[1], 1); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A59[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[1] path=preserve-closure:P2/S66/S65/S63/A59[1]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S65.f_S63.f_A59[2], 1); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A59[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58[2] path=preserve-closure:P2/S66/S65/S63/A59[2]/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S65.f_S63.f_L60, 4); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_L60, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=preserve-closure:P2/S66/S65/S63/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S65.f_S63.f_A62[0], 4); memcpy(&af_w, &af_wp_P2.v.f_S65.f_S63.f_A62[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61[0] path=preserve-closure:P2/S66/S65/S63/A62[0]/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S65.f_L64, 4); memcpy(&af_w, &af_wp_P2.v.f_S65.f_L64, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L64 path=preserve-closure:P2/S66/S65/L64 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A68[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A68[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67[0] path=preserve-closure:P3/S74/A68[0]/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L69, 1); memcpy(&af_w, &af_wp_P3.v.f_L69, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69 path=preserve-closure:P3/S74/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S72.f_L70, 4); memcpy(&af_w, &af_wp_P3.v.f_S72.f_L70, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L70 path=preserve-closure:P3/S74/S72/L70 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_S72.f_L71, 4); memcpy(&af_w, &af_wp_P3.v.f_S72.f_L71, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71 path=preserve-closure:P3/S74/S72/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_L73, 4); memcpy(&af_w, &af_wp_P3.v.f_L73, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73 path=preserve-closure:P3/S74/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 8); memcpy(&af_w, &af_wp_P4.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75 path=preserve-closure:P4/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L76, 4); memcpy(&af_w, &af_wp_P5.v.f_L76, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76 path=preserve-closure:P5/S77/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L78, 4); memcpy(&af_w, &af_wp_P6.v.f_L78, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L78 path=preserve-closure:P6/S80/L78 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L79, 1); memcpy(&af_w, &af_wp_P6.v.f_L79, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L79 path=preserve-closure:P6/S80/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 4); memcpy(&af_w, &af_wp_P7.v, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L81 path=preserve-closure:P7/L81 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v, 2); memcpy(&af_w, &af_wp_P8.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L82 path=preserve-closure:P8/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A84[0], 8); memcpy(&af_w, &af_wp_P9.v.f_A84[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L83[0] path=preserve-closure:P9/S85/A84[0]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_A84[1], 8); memcpy(&af_w, &af_wp_P9.v.f_A84[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L83[1] path=preserve-closure:P9/S85/A84[1]/L83 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L86, 8); memcpy(&af_w, &af_wp_P10.v.f_L86, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L86 path=preserve-closure:P10/S88/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_L87, 2); memcpy(&af_w, &af_wp_P10.v.f_L87, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L87 path=preserve-closure:P10/S88/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A90[0], 8); memcpy(&af_w, &af_exp.f_A90[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L89[0] path=RET/S99/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A90[1], 8); memcpy(&af_w, &af_exp.f_A90[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L89[1] path=RET/S99/A90[1]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A90[2], 8); memcpy(&af_w, &af_exp.f_A90[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L89[2] path=RET/S99/A90[2]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A90[3], 8); memcpy(&af_w, &af_exp.f_A90[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L89[3] path=RET/S99/A90[3]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A92[0], 8); memcpy(&af_w, &af_exp.f_A92[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L91[0] path=RET/S99/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A92[1], 8); memcpy(&af_w, &af_exp.f_A92[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L91[1] path=RET/S99/A92[1]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L93, 8); memcpy(&af_w, &af_exp.f_L93, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L93 path=RET/S99/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L94, 8); memcpy(&af_w, &af_exp.f_L94, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L94 path=RET/S99/L94 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A96[0], 4); memcpy(&af_w, &af_exp.f_A96[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L95[0] path=RET/S99/A96[0]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A96[1], 4); memcpy(&af_w, &af_exp.f_A96[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L95[1] path=RET/S99/A96[1]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A96[2], 4); memcpy(&af_w, &af_exp.f_A96[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L95[2] path=RET/S99/A96[2]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A96[3], 4); memcpy(&af_w, &af_exp.f_A96[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L95[3] path=RET/S99/A96[3]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A98[0], 4); memcpy(&af_w, &af_exp.f_A98[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L97[0] path=RET/S99/A98[0]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A98[1], 4); memcpy(&af_w, &af_exp.f_A98[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L97[1] path=RET/S99/A98[1]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A98[2], 4); memcpy(&af_w, &af_exp.f_A98[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L97[2] path=RET/S99/A98[2]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A98[3], 4); memcpy(&af_w, &af_exp.f_A98[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L97[3] path=RET/S99/A98[3]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A90[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L89[0] path=cross:RET/S99/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A90[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L89[1] path=cross:RET/S99/A90[1]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[2], 8); memcpy(&af_w, &af_rc_cl.v.f_A90[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L89[2] path=cross:RET/S99/A90[2]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[3], 8); memcpy(&af_w, &af_rc_cl.v.f_A90[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L89[3] path=cross:RET/S99/A90[3]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[0], 8); memcpy(&af_w, &af_rc_cl.v.f_A92[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L91[0] path=cross:RET/S99/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[1], 8); memcpy(&af_w, &af_rc_cl.v.f_A92[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L91[1] path=cross:RET/S99/A92[1]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L93, 8); memcpy(&af_w, &af_rc_cl.v.f_L93, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L93 path=cross:RET/S99/L93 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L94, 8); memcpy(&af_w, &af_rc_cl.v.f_L94, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L94 path=cross:RET/S99/L94 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A96[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A96[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L95[0] path=cross:RET/S99/A96[0]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A96[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A96[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L95[1] path=cross:RET/S99/A96[1]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A96[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A96[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L95[2] path=cross:RET/S99/A96[2]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A96[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A96[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L95[3] path=cross:RET/S99/A96[3]/L95 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A98[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L97[0] path=cross:RET/S99/A98[0]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[1], 4); memcpy(&af_w, &af_rc_cl.v.f_A98[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L97[1] path=cross:RET/S99/A98[1]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[2], 4); memcpy(&af_w, &af_rc_cl.v.f_A98[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L97[2] path=cross:RET/S99/A98[2]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A98[3], 4); memcpy(&af_w, &af_rc_cl.v.f_A98[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L97[3] path=cross:RET/S99/A98[3]/L97 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
