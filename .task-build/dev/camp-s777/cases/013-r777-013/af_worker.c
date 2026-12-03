/* AUTO-GENERATED two-direction oracle worker for case r777-013. */
#define _POSIX_C_SOURCE 200809L
#include "af_types.h"
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

extern void af_native_dump_layout(FILE *f);
extern af_R_t af_native_fn(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11);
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
extern af_arg_P11_t af_obs_P11;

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

static ffi_type *af_ffi_S10_el[] = {
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_sint8,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S10 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S10_el };

static ffi_type *af_ffi_S13_el[] = {
    &ffi_type_uint16,
    &ffi_type_sint8,
    &af_ffi_S10,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S13 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S13_el };

static ffi_type *af_ffi_S15_el[] = {
    &ffi_type_float,
    &af_ffi_S13,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S15 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S15_el };

static ffi_type *af_ffi_S18_el[] = {
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S18 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S18_el };

static ffi_type *af_ffi_S21_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S21 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S21_el };

static ffi_type *af_ffi_S25_el[] = {
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S25 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S25_el };

static ffi_type *af_ffi_S28_el[] = {
    &ffi_type_uint16,
    &af_ffi_S25,
    &af_ffi_S25,
    &af_ffi_S25,
    &af_ffi_S25,
    &ffi_type_sint8,
    NULL
};
static ffi_type af_ffi_S28 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S28_el };

static ffi_type *af_ffi_S36_el[] = {
    &ffi_type_double,
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S36 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S36_el };

static ffi_type *af_ffi_S38_el[] = {
    &ffi_type_double,
    NULL
};
static ffi_type af_ffi_S38 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S38_el };

static ffi_type *af_ffi_S39_el[] = {
    &af_ffi_S38,
    NULL
};
static ffi_type af_ffi_S39 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S39_el };

static ffi_type *af_ffi_S44_el[] = {
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint8,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S44 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S44_el };

static ffi_type *af_ffi_S51_el[] = {
    &af_ffi_S44,
    &ffi_type_uint64,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S51 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S51_el };

static ffi_type *af_ffi_S54_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S54 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S54_el };

static ffi_type *af_ffi_S56_el[] = {
    &af_ffi_S51,
    &af_ffi_S54,
    &af_ffi_S54,
    &af_ffi_S54,
    NULL
};
static ffi_type af_ffi_S56 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S56_el };

static ffi_type *af_ffi_S62_el[] = {
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_float,
    NULL
};
static ffi_type af_ffi_S62 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S62_el };

static ffi_type *af_ffi_S68_el[] = {
    &ffi_type_sint32,
    NULL
};
static ffi_type af_ffi_S68 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S68_el };

static ffi_type *af_ffi_S78_el[] = {
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_double,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_uint64,
    NULL
};
static ffi_type af_ffi_S78 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S78_el };

static ffi_type *af_ffi_S80_el[] = {
    &ffi_type_uint64,
    &af_ffi_S68,
    &ffi_type_uint64,
    &af_ffi_S78,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S80 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S80_el };

static ffi_type *af_ffi_S81_el[] = {
    &af_ffi_S62,
    &ffi_type_uint64,
    &ffi_type_uint64,
    &ffi_type_float,
    &af_ffi_S80,
    NULL
};
static ffi_type af_ffi_S81 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S81_el };

static ffi_type *af_ffi_S93_el[] = {
    &ffi_type_float,
    &ffi_type_sint32,
    &ffi_type_sint32,
    &ffi_type_float,
    &ffi_type_float,
    &ffi_type_uint16,
    NULL
};
static ffi_type af_ffi_S93 = { 0, 0, FFI_TYPE_STRUCT, af_ffi_S93_el };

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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S13, af_off);
        printf("FL S13 %zu %u\n", (size_t)af_ffi_S13.size, (unsigned)af_ffi_S13.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S13.elements[af_i] != NULL) {
                printf("FO S13 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S13 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S25, af_off);
        printf("FL S25 %zu %u\n", (size_t)af_ffi_S25.size, (unsigned)af_ffi_S25.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S25.elements[af_i] != NULL) {
                printf("FO S25 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S25 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S38, af_off);
        printf("FL S38 %zu %u\n", (size_t)af_ffi_S38.size, (unsigned)af_ffi_S38.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S38.elements[af_i] != NULL) {
                printf("FO S38 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S38 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S51, af_off);
        printf("FL S51 %zu %u\n", (size_t)af_ffi_S51.size, (unsigned)af_ffi_S51.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S51.elements[af_i] != NULL) {
                printf("FO S51 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S51 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S44, af_off);
        printf("FL S44 %zu %u\n", (size_t)af_ffi_S44.size, (unsigned)af_ffi_S44.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S44.elements[af_i] != NULL) {
                printf("FO S44 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S44 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S54, af_off);
        printf("FL S54 %zu %u\n", (size_t)af_ffi_S54.size, (unsigned)af_ffi_S54.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S54.elements[af_i] != NULL) {
                printf("FO S54 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S54 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S62, af_off);
        printf("FL S62 %zu %u\n", (size_t)af_ffi_S62.size, (unsigned)af_ffi_S62.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S62.elements[af_i] != NULL) {
                printf("FO S62 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S62 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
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
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S68, af_off);
        printf("FL S68 %zu %u\n", (size_t)af_ffi_S68.size, (unsigned)af_ffi_S68.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S68.elements[af_i] != NULL) {
                printf("FO S68 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S68 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S78, af_off);
        printf("FL S78 %zu %u\n", (size_t)af_ffi_S78.size, (unsigned)af_ffi_S78.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S78.elements[af_i] != NULL) {
                printf("FO S78 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S78 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
    {
        size_t af_off[512];
        ffi_status af_st = ffi_get_struct_offsets(FFI_DEFAULT_ABI, &af_ffi_S93, af_off);
        printf("FL S93 %zu %u\n", (size_t)af_ffi_S93.size, (unsigned)af_ffi_S93.alignment);
        if (af_st == FFI_OK) {
            unsigned af_i = 0;
            while (af_ffi_S93.elements[af_i] != NULL) {
                printf("FO S93 %u %zu\n", af_i, af_off[af_i]);
                ++af_i;
            }
        } else {
            printf("AFDIFF category=layout dir=both id=S93 path=ffi_get_struct_offsets want=FFI_OK got=%d\n", (int)af_st);
        }
    }
}

static af_R_t af_expected(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
    af_R_t af_r;
    af_r.f_A83[0] = (float)((p_P6.f_L27) + (p_P2.f_S13.f_S10.f_L8));
    af_r.f_A85[0] = (int32_t)(p_P10.f_S51.f_A50[2]);
    af_r.f_L86 = (int32_t)(p_P10.f_S51.f_A50[2]);
    af_r.f_A88[0] = (float)((p_P11.f_S62.f_L57) + (1));
    af_r.f_A90[0] = (float)((p_P9.f_S38.f_L37) + (1));
    af_r.f_A92[0] = (uint16_t)((p_P11.f_S62.f_L61) + (p_P3.f_A17[0]));
    return af_r;
}

static void af_load_P0(af_arg_P0_t *dst) {
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P1(af_arg_P1_t *dst) {
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P2(af_arg_P2_t *dst) {
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_A3[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S13.f_L4, &af_b, 2); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S13.f_L5, &af_b, 1); }
    { uint64_t af_b = 0x0000000000008000ULL; memcpy(&(*dst).f_S13.f_S10.f_A7[0], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S13.f_S10.f_A7[1], &af_b, 2); }
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_S13.f_S10.f_A7[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S13.f_S10.f_L8, &af_b, 1); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_S13.f_S10.f_L9, &af_b, 4); }
    { uint64_t af_b = 0x4028400000000000ULL; memcpy(&(*dst).f_S13.f_A12[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000042800000ULL; memcpy(&(*dst).f_L14, &af_b, 4); }
}

static void af_load_P3(af_arg_P3_t *dst) {
    { uint64_t af_b = 0x4008000000000000ULL; memcpy(&(*dst).f_A17[0], &af_b, 8); }
    { uint64_t af_b = 0x4028400000000000ULL; memcpy(&(*dst).f_A17[1], &af_b, 8); }
    { uint64_t af_b = 0x4030000000000000ULL; memcpy(&(*dst).f_A17[2], &af_b, 8); }
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst).f_A17[3], &af_b, 8); }
}

static void af_load_P4(af_arg_P4_t *dst) {
    { uint64_t af_b = 0x4059200000000000ULL; memcpy(&(*dst), &af_b, 8); }
}

static void af_load_P5(af_arg_P5_t *dst) {
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_L20, &af_b, 4); }
}

static void af_load_P6(af_arg_P6_t *dst) {
    { uint64_t af_b = 0x000000000000ffffULL; memcpy(&(*dst).f_L22, &af_b, 2); }
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_A26[0].f_A24[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_A26[1].f_A24[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_A26[2].f_A24[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_A26[3].f_A24[0], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_L27, &af_b, 1); }
}

static void af_load_P7(af_arg_P7_t *dst) {
    { uint64_t af_b = 0x0000000000007fffULL; memcpy(&(*dst), &af_b, 2); }
}

static void af_load_P8(af_arg_P8_t *dst) {
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_L30, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_L31, &af_b, 4); }
    { uint64_t af_b = 0x0000000040800000ULL; memcpy(&(*dst).f_L32, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_L33, &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_A35[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A35[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A35[2], &af_b, 4); }
}

static void af_load_P9(af_arg_P9_t *dst) {
    { uint64_t af_b = 0x3fe0000000000000ULL; memcpy(&(*dst).f_S38.f_L37, &af_b, 8); }
}

static void af_load_P10(af_arg_P10_t *dst) {
    { uint64_t af_b = 0x00000000000000feULL; memcpy(&(*dst).f_S51.f_S44.f_A41[0], &af_b, 1); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S51.f_S44.f_A41[1], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S51.f_S44.f_A41[2], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000080ULL; memcpy(&(*dst).f_S51.f_S44.f_A41[3], &af_b, 1); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S51.f_S44.f_A43[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S51.f_S44.f_A43[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S51.f_S44.f_A43[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000002ULL; memcpy(&(*dst).f_S51.f_S44.f_A43[3], &af_b, 4); }
    { uint64_t af_b = 0x8000000000000000ULL; memcpy(&(*dst).f_S51.f_L45, &af_b, 8); }
    { uint64_t af_b = 0x0000000040f80000ULL; memcpy(&(*dst).f_S51.f_A47[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000043800000ULL; memcpy(&(*dst).f_S51.f_A47[1], &af_b, 4); }
    { uint64_t af_b = 0x0000000042c90000ULL; memcpy(&(*dst).f_S51.f_A47[2], &af_b, 4); }
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_S51.f_A47[3], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_S51.f_L48, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S51.f_A50[0], &af_b, 2); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S51.f_A50[1], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000010ULL; memcpy(&(*dst).f_S51.f_A50[2], &af_b, 2); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_S51.f_A50[3], &af_b, 2); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A55[0].f_A53[0], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A55[0].f_A53[1], &af_b, 4); }
    { uint64_t af_b = 0x000000007fffffffULL; memcpy(&(*dst).f_A55[1].f_A53[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000080000000ULL; memcpy(&(*dst).f_A55[1].f_A53[1], &af_b, 4); }
    { uint64_t af_b = 0x00000000fffffffeULL; memcpy(&(*dst).f_A55[2].f_A53[0], &af_b, 4); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_A55[2].f_A53[1], &af_b, 4); }
}

static void af_load_P11(af_arg_P11_t *dst) {
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S62.f_L57, &af_b, 4); }
    { uint64_t af_b = 0x0000000012345678ULL; memcpy(&(*dst).f_S62.f_L58, &af_b, 4); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S62.f_L59, &af_b, 8); }
    { uint64_t af_b = 0x0000000000000000ULL; memcpy(&(*dst).f_S62.f_L60, &af_b, 8); }
    { uint64_t af_b = 0x000000003f800000ULL; memcpy(&(*dst).f_S62.f_L61, &af_b, 4); }
    { uint64_t af_b = 0x0000000000000100ULL; memcpy(&(*dst).f_A64[0], &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_A64[1], &af_b, 8); }
    { uint64_t af_b = 0x0000000041c60000ULL; memcpy(&(*dst).f_L65, &af_b, 4); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S80.f_L66, &af_b, 8); }
    { uint64_t af_b = 0x00000000ffffffffULL; memcpy(&(*dst).f_S80.f_S68.f_L67, &af_b, 4); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S80.f_A70[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S80.f_S78.f_A72[0], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S80.f_S78.f_A72[1], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S80.f_S78.f_A72[2], &af_b, 8); }
    { uint64_t af_b = 0x3fc0000000000000ULL; memcpy(&(*dst).f_S80.f_S78.f_A74[0], &af_b, 8); }
    { uint64_t af_b = 0x4050000000000000ULL; memcpy(&(*dst).f_S80.f_S78.f_A74[1], &af_b, 8); }
    { uint64_t af_b = 0x4090000000000000ULL; memcpy(&(*dst).f_S80.f_S78.f_A74[2], &af_b, 8); }
    { uint64_t af_b = 0x4004000000000000ULL; memcpy(&(*dst).f_S80.f_S78.f_A74[3], &af_b, 8); }
    { uint64_t af_b = 0x123456789abcdef0ULL; memcpy(&(*dst).f_S80.f_S78.f_L75, &af_b, 8); }
    { uint64_t af_b = 0xffffffffffffffffULL; memcpy(&(*dst).f_S80.f_S78.f_A77[0], &af_b, 8); }
    { uint64_t af_b = 0x0000000000000001ULL; memcpy(&(*dst).f_S80.f_S78.f_A77[1], &af_b, 8); }
    { uint64_t af_b = 0x00000000000000ffULL; memcpy(&(*dst).f_S80.f_L79, &af_b, 2); }
}

static af_R_t af_direct_adapter(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
    return af_native_fn(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9, p_P10, p_P11);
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
    af_arg_P11_t l_P11;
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
    memcpy(&l_P11, args[11], sizeof(l_P11));
    af_R_t af_r = af_direct_adapter(l_P0, l_P1, l_P2, l_P3, l_P4, l_P5, l_P6, l_P7, l_P8, l_P9, l_P10, l_P11);
    memcpy(out, &af_r, sizeof(af_r));
}

typedef af_R_t (*af_closure_fn_t)(af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11);
static af_R_t af_closure_adapter(void *code, af_arg_P0_t p_P0, af_arg_P1_t p_P1, af_arg_P2_t p_P2, af_arg_P3_t p_P3, af_arg_P4_t p_P4, af_arg_P5_t p_P5, af_arg_P6_t p_P6, af_arg_P7_t p_P7, af_arg_P8_t p_P8, af_arg_P9_t p_P9, af_arg_P10_t p_P10, af_arg_P11_t p_P11) {
    return ((af_closure_fn_t)code)(p_P0, p_P1, p_P2, p_P3, p_P4, p_P5, p_P6, p_P7, p_P8, p_P9, p_P10, p_P11);
}

int main(void) {
    unsigned n_direct = 0, n_call = 0, n_clo = 0;
    printf("AFREPORT 1\n");
    printf("AFCASE r777-013\n");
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
    struct af_w_P11 { uint64_t g0; af_arg_P11_t v; uint64_t g1; };
    static struct af_w_P11 af_wc_P11, af_wl_P11, af_wp_P11;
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
    af_load_P11(&af_wc_P11.v);
    af_load_P11(&af_wl_P11.v);
    af_load_P11(&af_wp_P11.v);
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
    af_wc_P11.g0 = af_guard_magic("arg:P11:call:g0"); af_wc_P11.g1 = af_guard_magic("arg:P11:call:g1");
    af_wl_P11.g0 = af_guard_magic("arg:P11:closure:g0"); af_wl_P11.g1 = af_guard_magic("arg:P11:closure:g1");
    af_wp_P11.g0 = af_guard_magic("arg:P11:pristine:g0"); af_wp_P11.g1 = af_guard_magic("arg:P11:pristine:g1");
    af_rc_call.g0 = af_guard_magic("ret:call:g0"); af_rc_call.g1 = af_guard_magic("ret:call:g1");
    af_rc_cl.g0 = af_guard_magic("ret:closure:g0"); af_rc_cl.g1 = af_guard_magic("ret:closure:g1");
    ffi_type *af_argtypes[13];
    af_argtypes[0] = &ffi_type_double;
    af_argtypes[1] = &ffi_type_double;
    af_argtypes[2] = &af_ffi_S15;
    af_argtypes[3] = &af_ffi_S18;
    af_argtypes[4] = &ffi_type_double;
    af_argtypes[5] = &af_ffi_S21;
    af_argtypes[6] = &af_ffi_S28;
    af_argtypes[7] = &ffi_type_uint16;
    af_argtypes[8] = &af_ffi_S36;
    af_argtypes[9] = &af_ffi_S39;
    af_argtypes[10] = &af_ffi_S56;
    af_argtypes[11] = &af_ffi_S81;
    af_argtypes[12] = NULL;
    ffi_type *af_rtype = &af_ffi_S93;
    ffi_cif af_cif;
    ffi_status af_st = ffi_prep_cif(&af_cif, FFI_DEFAULT_ABI, 12, af_rtype, af_argtypes);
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
    af_vals[11] = &af_wc_P11.v;
    af_R_t af_exp = af_expected(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v, af_wp_P10.v, af_wp_P11.v);
    af_R_t af_dir = af_direct_adapter(af_wp_P0.v, af_wp_P1.v, af_wp_P2.v, af_wp_P3.v, af_wp_P4.v, af_wp_P5.v, af_wp_P6.v, af_wp_P7.v, af_wp_P8.v, af_wp_P9.v, af_wp_P10.v, af_wp_P11.v);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A83[0], 4); memcpy(&af_w, &af_exp.f_A83[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L82[0] path=RET/S93/A83[0]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A85[0], 4); memcpy(&af_w, &af_exp.f_A85[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L84[0] path=RET/S93/A85[0]/L84 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_L86, 4); memcpy(&af_w, &af_exp.f_L86, 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L86 path=RET/S93/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A88[0], 4); memcpy(&af_w, &af_exp.f_A88[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L87[0] path=RET/S93/A88[0]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A90[0], 4); memcpy(&af_w, &af_exp.f_A90[0], 4); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L89[0] path=RET/S93/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_dir.f_A92[0], 2); memcpy(&af_w, &af_exp.f_A92[0], 2); ++n_direct;
      if (af_g != af_w) printf("AFDIFF category=ret dir=direct id=L91[0] path=RET/S93/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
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
    af_check_guard(af_wp_P11.g0, af_guard_magic("arg:P11:pristine:g0"), "direct", "arg:P11:pristine:g0", &n_direct);
    af_check_guard(af_wp_P11.g1, af_guard_magic("arg:P11:pristine:g1"), "direct", "arg:P11:pristine:g1", &n_direct);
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
    af_check_guard(af_wc_P11.g0, af_guard_magic("arg:P11:call:g0"), "call", "arg:P11:call:g0", &n_call);
    af_check_guard(af_wc_P11.g1, af_guard_magic("arg:P11:call:g1"), "call", "arg:P11:call:g1", &n_call);
    af_check_guard(af_rc_call.g0, af_guard_magic("ret:call:g0"), "call", "ret:call:g0", &n_call);
    af_check_guard(af_rc_call.g1, af_guard_magic("ret:call:g1"), "call", "ret:call:g1", &n_call);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wc_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wc_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A3[0], 4); memcpy(&af_w, &af_wc_P2.v.f_A3[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0] path=P2/S15/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_L4, 2); memcpy(&af_w, &af_wc_P2.v.f_S13.f_L4, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=P2/S15/S13/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_L5, 1); memcpy(&af_w, &af_wc_P2.v.f_S13.f_L5, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=P2/S15/S13/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_A7[0], 2); memcpy(&af_w, &af_wc_P2.v.f_S13.f_S10.f_A7[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=P2/S15/S13/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_A7[1], 2); memcpy(&af_w, &af_wc_P2.v.f_S13.f_S10.f_A7[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=P2/S15/S13/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_A7[2], 2); memcpy(&af_w, &af_wc_P2.v.f_S13.f_S10.f_A7[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[2] path=P2/S15/S13/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_L8, 1); memcpy(&af_w, &af_wc_P2.v.f_S13.f_S10.f_L8, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=P2/S15/S13/S10/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_L9, 4); memcpy(&af_w, &af_wc_P2.v.f_S13.f_S10.f_L9, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=P2/S15/S13/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_A12[0], 8); memcpy(&af_w, &af_wc_P2.v.f_S13.f_A12[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=P2/S15/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L14, 4); memcpy(&af_w, &af_wc_P2.v.f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=P2/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A17[0], 8); memcpy(&af_w, &af_wc_P3.v.f_A17[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[0] path=P3/S18/A17[0]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A17[1], 8); memcpy(&af_w, &af_wc_P3.v.f_A17[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[1] path=P3/S18/A17[1]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A17[2], 8); memcpy(&af_w, &af_wc_P3.v.f_A17[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[2] path=P3/S18/A17[2]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A17[3], 8); memcpy(&af_w, &af_wc_P3.v.f_A17[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[3] path=P3/S18/A17[3]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 8); memcpy(&af_w, &af_wc_P4.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=P4/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L20, 4); memcpy(&af_w, &af_wc_P5.v.f_L20, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=P5/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L22, 2); memcpy(&af_w, &af_wc_P6.v.f_L22, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=P6/S28/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A26[0].f_A24[0], 1); memcpy(&af_w, &af_wc_P6.v.f_A26[0].f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][0] path=P6/S28/A26[0]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A26[1].f_A24[0], 1); memcpy(&af_w, &af_wc_P6.v.f_A26[1].f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][0] path=P6/S28/A26[1]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A26[2].f_A24[0], 1); memcpy(&af_w, &af_wc_P6.v.f_A26[2].f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[2][0] path=P6/S28/A26[2]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A26[3].f_A24[0], 1); memcpy(&af_w, &af_wc_P6.v.f_A26[3].f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[3][0] path=P6/S28/A26[3]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L27, 1); memcpy(&af_w, &af_wc_P6.v.f_L27, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=P6/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 2); memcpy(&af_w, &af_wc_P7.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=P7/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L30, 8); memcpy(&af_w, &af_wc_P8.v.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=P8/S36/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L31, 4); memcpy(&af_w, &af_wc_P8.v.f_L31, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=P8/S36/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L32, 4); memcpy(&af_w, &af_wc_P8.v.f_L32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=P8/S36/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L33, 4); memcpy(&af_w, &af_wc_P8.v.f_L33, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=P8/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A35[0], 4); memcpy(&af_w, &af_wc_P8.v.f_A35[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0] path=P8/S36/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A35[1], 4); memcpy(&af_w, &af_wc_P8.v.f_A35[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[1] path=P8/S36/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A35[2], 4); memcpy(&af_w, &af_wc_P8.v.f_A35[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[2] path=P8/S36/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S38.f_L37, 8); memcpy(&af_w, &af_wc_P9.v.f_S38.f_L37, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=P9/S39/S38/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A41[0], 1); memcpy(&af_w, &af_wc_P10.v.f_S51.f_S44.f_A41[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=P10/S56/S51/S44/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A41[1], 1); memcpy(&af_w, &af_wc_P10.v.f_S51.f_S44.f_A41[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[1] path=P10/S56/S51/S44/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A41[2], 1); memcpy(&af_w, &af_wc_P10.v.f_S51.f_S44.f_A41[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[2] path=P10/S56/S51/S44/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A41[3], 1); memcpy(&af_w, &af_wc_P10.v.f_S51.f_S44.f_A41[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[3] path=P10/S56/S51/S44/A41[3]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A43[0], 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_S44.f_A43[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[0] path=P10/S56/S51/S44/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A43[1], 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_S44.f_A43[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[1] path=P10/S56/S51/S44/A43[1]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A43[2], 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_S44.f_A43[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[2] path=P10/S56/S51/S44/A43[2]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A43[3], 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_S44.f_A43[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[3] path=P10/S56/S51/S44/A43[3]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_L45, 8); memcpy(&af_w, &af_wc_P10.v.f_S51.f_L45, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=P10/S56/S51/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A47[0], 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_A47[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0] path=P10/S56/S51/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A47[1], 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_A47[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1] path=P10/S56/S51/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A47[2], 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_A47[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[2] path=P10/S56/S51/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A47[3], 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_A47[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[3] path=P10/S56/S51/A47[3]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_L48, 4); memcpy(&af_w, &af_wc_P10.v.f_S51.f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=P10/S56/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A50[0], 2); memcpy(&af_w, &af_wc_P10.v.f_S51.f_A50[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[0] path=P10/S56/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A50[1], 2); memcpy(&af_w, &af_wc_P10.v.f_S51.f_A50[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[1] path=P10/S56/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A50[2], 2); memcpy(&af_w, &af_wc_P10.v.f_S51.f_A50[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[2] path=P10/S56/S51/A50[2]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A50[3], 2); memcpy(&af_w, &af_wc_P10.v.f_S51.f_A50[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[3] path=P10/S56/S51/A50[3]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[0].f_A53[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A55[0].f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0][0] path=P10/S56/A55[0]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[0].f_A53[1], 4); memcpy(&af_w, &af_wc_P10.v.f_A55[0].f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0][1] path=P10/S56/A55[0]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[1].f_A53[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A55[1].f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[1][0] path=P10/S56/A55[1]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[1].f_A53[1], 4); memcpy(&af_w, &af_wc_P10.v.f_A55[1].f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[1][1] path=P10/S56/A55[1]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[2].f_A53[0], 4); memcpy(&af_w, &af_wc_P10.v.f_A55[2].f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[2][0] path=P10/S56/A55[2]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[2].f_A53[1], 4); memcpy(&af_w, &af_wc_P10.v.f_A55[2].f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[2][1] path=P10/S56/A55[2]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L57, 4); memcpy(&af_w, &af_wc_P11.v.f_S62.f_L57, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57 path=P11/S81/S62/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L58, 4); memcpy(&af_w, &af_wc_P11.v.f_S62.f_L58, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=P11/S81/S62/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L59, 8); memcpy(&af_w, &af_wc_P11.v.f_S62.f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=P11/S81/S62/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L60, 8); memcpy(&af_w, &af_wc_P11.v.f_S62.f_L60, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=P11/S81/S62/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L61, 4); memcpy(&af_w, &af_wc_P11.v.f_S62.f_L61, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=P11/S81/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A64[0], 8); memcpy(&af_w, &af_wc_P11.v.f_A64[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0] path=P11/S81/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A64[1], 8); memcpy(&af_w, &af_wc_P11.v.f_A64[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1] path=P11/S81/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L65, 4); memcpy(&af_w, &af_wc_P11.v.f_L65, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65 path=P11/S81/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_L66, 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_L66, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66 path=P11/S81/S80/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S68.f_L67, 4); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S68.f_L67, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67 path=P11/S81/S80/S68/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_A70[0], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_A70[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69[0] path=P11/S81/S80/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A72[0], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A72[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71[0] path=P11/S81/S80/S78/A72[0]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A72[1], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A72[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71[1] path=P11/S81/S80/S78/A72[1]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A72[2], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A72[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71[2] path=P11/S81/S80/S78/A72[2]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A74[0], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A74[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[0] path=P11/S81/S80/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A74[1], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A74[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[1] path=P11/S81/S80/S78/A74[1]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A74[2], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A74[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[2] path=P11/S81/S80/S78/A74[2]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A74[3], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A74[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[3] path=P11/S81/S80/S78/A74[3]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_L75, 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_L75, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75 path=P11/S81/S80/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A77[0], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A77[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[0] path=P11/S81/S80/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A77[1], 8); memcpy(&af_w, &af_wc_P11.v.f_S80.f_S78.f_A77[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[1] path=P11/S81/S80/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_L79, 2); memcpy(&af_w, &af_wc_P11.v.f_S80.f_L79, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L79 path=P11/S81/S80/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L0 path=preserve:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L1 path=preserve:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_A3[0], 4); memcpy(&af_w, &af_wp_P2.v.f_A3[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L2[0] path=preserve:P2/S15/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S13.f_L4, 2); memcpy(&af_w, &af_wp_P2.v.f_S13.f_L4, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L4 path=preserve:P2/S15/S13/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S13.f_L5, 1); memcpy(&af_w, &af_wp_P2.v.f_S13.f_L5, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L5 path=preserve:P2/S15/S13/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S13.f_S10.f_A7[0], 2); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_A7[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[0] path=preserve:P2/S15/S13/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S13.f_S10.f_A7[1], 2); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_A7[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[1] path=preserve:P2/S15/S13/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S13.f_S10.f_A7[2], 2); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_A7[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L6[2] path=preserve:P2/S15/S13/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S13.f_S10.f_L8, 1); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_L8, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L8 path=preserve:P2/S15/S13/S10/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S13.f_S10.f_L9, 4); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_L9, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L9 path=preserve:P2/S15/S13/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_S13.f_A12[0], 8); memcpy(&af_w, &af_wp_P2.v.f_S13.f_A12[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L11[0] path=preserve:P2/S15/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P2.v.f_L14, 4); memcpy(&af_w, &af_wp_P2.v.f_L14, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L14 path=preserve:P2/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A17[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A17[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[0] path=preserve:P3/S18/A17[0]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A17[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A17[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[1] path=preserve:P3/S18/A17[1]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A17[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A17[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[2] path=preserve:P3/S18/A17[2]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P3.v.f_A17[3], 8); memcpy(&af_w, &af_wp_P3.v.f_A17[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L16[3] path=preserve:P3/S18/A17[3]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P4.v, 8); memcpy(&af_w, &af_wp_P4.v, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L19 path=preserve:P4/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P5.v.f_L20, 4); memcpy(&af_w, &af_wp_P5.v.f_L20, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L20 path=preserve:P5/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L22, 2); memcpy(&af_w, &af_wp_P6.v.f_L22, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L22 path=preserve:P6/S28/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A26[0].f_A24[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A26[0].f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[0][0] path=preserve:P6/S28/A26[0]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A26[1].f_A24[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A26[1].f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[1][0] path=preserve:P6/S28/A26[1]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A26[2].f_A24[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A26[2].f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[2][0] path=preserve:P6/S28/A26[2]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_A26[3].f_A24[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A26[3].f_A24[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L23[3][0] path=preserve:P6/S28/A26[3]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P6.v.f_L27, 1); memcpy(&af_w, &af_wp_P6.v.f_L27, 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L27 path=preserve:P6/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P7.v, 2); memcpy(&af_w, &af_wp_P7.v, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L29 path=preserve:P7/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L30, 8); memcpy(&af_w, &af_wp_P8.v.f_L30, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L30 path=preserve:P8/S36/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L31, 4); memcpy(&af_w, &af_wp_P8.v.f_L31, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L31 path=preserve:P8/S36/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L32, 4); memcpy(&af_w, &af_wp_P8.v.f_L32, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L32 path=preserve:P8/S36/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_L33, 4); memcpy(&af_w, &af_wp_P8.v.f_L33, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L33 path=preserve:P8/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A35[0], 4); memcpy(&af_w, &af_wp_P8.v.f_A35[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[0] path=preserve:P8/S36/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A35[1], 4); memcpy(&af_w, &af_wp_P8.v.f_A35[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[1] path=preserve:P8/S36/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P8.v.f_A35[2], 4); memcpy(&af_w, &af_wp_P8.v.f_A35[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L34[2] path=preserve:P8/S36/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P9.v.f_S38.f_L37, 8); memcpy(&af_w, &af_wp_P9.v.f_S38.f_L37, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L37 path=preserve:P9/S39/S38/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_S44.f_A41[0], 1); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A41[0], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[0] path=preserve:P10/S56/S51/S44/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_S44.f_A41[1], 1); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A41[1], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[1] path=preserve:P10/S56/S51/S44/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_S44.f_A41[2], 1); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A41[2], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[2] path=preserve:P10/S56/S51/S44/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_S44.f_A41[3], 1); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A41[3], 1); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L40[3] path=preserve:P10/S56/S51/S44/A41[3]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_S44.f_A43[0], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A43[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[0] path=preserve:P10/S56/S51/S44/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_S44.f_A43[1], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A43[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[1] path=preserve:P10/S56/S51/S44/A43[1]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_S44.f_A43[2], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A43[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[2] path=preserve:P10/S56/S51/S44/A43[2]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_S44.f_A43[3], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A43[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L42[3] path=preserve:P10/S56/S51/S44/A43[3]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_L45, 8); memcpy(&af_w, &af_wp_P10.v.f_S51.f_L45, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L45 path=preserve:P10/S56/S51/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_A47[0], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A47[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[0] path=preserve:P10/S56/S51/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_A47[1], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A47[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[1] path=preserve:P10/S56/S51/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_A47[2], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A47[2], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[2] path=preserve:P10/S56/S51/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_A47[3], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A47[3], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L46[3] path=preserve:P10/S56/S51/A47[3]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_L48, 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_L48, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L48 path=preserve:P10/S56/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_A50[0], 2); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A50[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[0] path=preserve:P10/S56/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_A50[1], 2); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A50[1], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[1] path=preserve:P10/S56/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_A50[2], 2); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A50[2], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[2] path=preserve:P10/S56/S51/A50[2]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_S51.f_A50[3], 2); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A50[3], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L49[3] path=preserve:P10/S56/S51/A50[3]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A55[0].f_A53[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[0].f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0][0] path=preserve:P10/S56/A55[0]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A55[0].f_A53[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[0].f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[0][1] path=preserve:P10/S56/A55[0]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A55[1].f_A53[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[1].f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[1][0] path=preserve:P10/S56/A55[1]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A55[1].f_A53[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[1].f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[1][1] path=preserve:P10/S56/A55[1]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A55[2].f_A53[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[2].f_A53[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[2][0] path=preserve:P10/S56/A55[2]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P10.v.f_A55[2].f_A53[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[2].f_A53[1], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L52[2][1] path=preserve:P10/S56/A55[2]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S62.f_L57, 4); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L57, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L57 path=preserve:P11/S81/S62/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S62.f_L58, 4); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L58, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L58 path=preserve:P11/S81/S62/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S62.f_L59, 8); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L59, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L59 path=preserve:P11/S81/S62/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S62.f_L60, 8); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L60, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L60 path=preserve:P11/S81/S62/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S62.f_L61, 4); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L61, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L61 path=preserve:P11/S81/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_A64[0], 8); memcpy(&af_w, &af_wp_P11.v.f_A64[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[0] path=preserve:P11/S81/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_A64[1], 8); memcpy(&af_w, &af_wp_P11.v.f_A64[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L63[1] path=preserve:P11/S81/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_L65, 4); memcpy(&af_w, &af_wp_P11.v.f_L65, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L65 path=preserve:P11/S81/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_L66, 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_L66, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L66 path=preserve:P11/S81/S80/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S68.f_L67, 4); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S68.f_L67, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L67 path=preserve:P11/S81/S80/S68/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_A70[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_A70[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L69[0] path=preserve:P11/S81/S80/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A72[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A72[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71[0] path=preserve:P11/S81/S80/S78/A72[0]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A72[1], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A72[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71[1] path=preserve:P11/S81/S80/S78/A72[1]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A72[2], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A72[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L71[2] path=preserve:P11/S81/S80/S78/A72[2]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A74[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A74[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[0] path=preserve:P11/S81/S80/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A74[1], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A74[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[1] path=preserve:P11/S81/S80/S78/A74[1]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A74[2], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A74[2], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[2] path=preserve:P11/S81/S80/S78/A74[2]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A74[3], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A74[3], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L73[3] path=preserve:P11/S81/S80/S78/A74[3]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_L75, 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_L75, 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L75 path=preserve:P11/S81/S80/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A77[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A77[0], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[0] path=preserve:P11/S81/S80/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_S78.f_A77[1], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A77[1], 8); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L76[1] path=preserve:P11/S81/S80/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wc_P11.v.f_S80.f_L79, 2); memcpy(&af_w, &af_wp_P11.v.f_S80.f_L79, 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=arg dir=call id=L79 path=preserve:P11/S81/S80/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A83[0], 4); memcpy(&af_w, &af_exp.f_A83[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L82[0] path=RET/S93/A83[0]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A85[0], 4); memcpy(&af_w, &af_exp.f_A85[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L84[0] path=RET/S93/A85[0]/L84 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L86, 4); memcpy(&af_w, &af_exp.f_L86, 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L86 path=RET/S93/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A88[0], 4); memcpy(&af_w, &af_exp.f_A88[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L87[0] path=RET/S93/A88[0]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[0], 4); memcpy(&af_w, &af_exp.f_A90[0], 4); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L89[0] path=RET/S93/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[0], 2); memcpy(&af_w, &af_exp.f_A92[0], 2); ++n_call;
      if (af_g != af_w) printf("AFDIFF category=ret dir=call id=L91[0] path=RET/S93/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    void *af_code = NULL;
    ffi_closure *af_cl = ffi_closure_alloc(sizeof(ffi_closure), &af_code);
    if (!af_cl || !af_code) { printf("AFDIFF category=tool dir=closure id=closure_alloc path=ffi_closure_alloc\n"); return 2; }
    af_st = ffi_prep_closure_loc(af_cl, &af_cif, af_closure_cb, NULL, af_code);
    if (af_st != FFI_OK) { printf("AFDIFF category=tool dir=closure id=closure_prep path=ffi_prep_closure_loc got=%d\n", (int)af_st); return 2; }
    af_rc_cl.v = af_closure_adapter(af_code, af_wl_P0.v, af_wl_P1.v, af_wl_P2.v, af_wl_P3.v, af_wl_P4.v, af_wl_P5.v, af_wl_P6.v, af_wl_P7.v, af_wl_P8.v, af_wl_P9.v, af_wl_P10.v, af_wl_P11.v);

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
    af_check_guard(af_wl_P11.g0, af_guard_magic("arg:P11:closure:g0"), "closure", "arg:P11:closure:g0", &n_clo);
    af_check_guard(af_wl_P11.g1, af_guard_magic("arg:P11:closure:g1"), "closure", "arg:P11:closure:g1", &n_clo);
    af_check_guard(af_rc_cl.g0, af_guard_magic("ret:closure:g0"), "closure", "ret:closure:g0", &n_clo);
    af_check_guard(af_rc_cl.g1, af_guard_magic("ret:closure:g1"), "closure", "ret:closure:g1", &n_clo);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P0, 8); memcpy(&af_w, &af_wl_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P1, 8); memcpy(&af_w, &af_wl_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_A3[0], 4); memcpy(&af_w, &af_wl_P2.v.f_A3[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0] path=P2/S15/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_L4, 2); memcpy(&af_w, &af_wl_P2.v.f_S13.f_L4, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=P2/S15/S13/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_L5, 1); memcpy(&af_w, &af_wl_P2.v.f_S13.f_L5, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=P2/S15/S13/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_A7[0], 2); memcpy(&af_w, &af_wl_P2.v.f_S13.f_S10.f_A7[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=P2/S15/S13/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_A7[1], 2); memcpy(&af_w, &af_wl_P2.v.f_S13.f_S10.f_A7[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=P2/S15/S13/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_A7[2], 2); memcpy(&af_w, &af_wl_P2.v.f_S13.f_S10.f_A7[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[2] path=P2/S15/S13/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_L8, 1); memcpy(&af_w, &af_wl_P2.v.f_S13.f_S10.f_L8, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=P2/S15/S13/S10/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_S10.f_L9, 4); memcpy(&af_w, &af_wl_P2.v.f_S13.f_S10.f_L9, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=P2/S15/S13/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_S13.f_A12[0], 8); memcpy(&af_w, &af_wl_P2.v.f_S13.f_A12[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=P2/S15/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P2.f_L14, 4); memcpy(&af_w, &af_wl_P2.v.f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=P2/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A17[0], 8); memcpy(&af_w, &af_wl_P3.v.f_A17[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[0] path=P3/S18/A17[0]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A17[1], 8); memcpy(&af_w, &af_wl_P3.v.f_A17[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[1] path=P3/S18/A17[1]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A17[2], 8); memcpy(&af_w, &af_wl_P3.v.f_A17[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[2] path=P3/S18/A17[2]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P3.f_A17[3], 8); memcpy(&af_w, &af_wl_P3.v.f_A17[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[3] path=P3/S18/A17[3]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P4, 8); memcpy(&af_w, &af_wl_P4.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=P4/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P5.f_L20, 4); memcpy(&af_w, &af_wl_P5.v.f_L20, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=P5/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L22, 2); memcpy(&af_w, &af_wl_P6.v.f_L22, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=P6/S28/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A26[0].f_A24[0], 1); memcpy(&af_w, &af_wl_P6.v.f_A26[0].f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][0] path=P6/S28/A26[0]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A26[1].f_A24[0], 1); memcpy(&af_w, &af_wl_P6.v.f_A26[1].f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][0] path=P6/S28/A26[1]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A26[2].f_A24[0], 1); memcpy(&af_w, &af_wl_P6.v.f_A26[2].f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[2][0] path=P6/S28/A26[2]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_A26[3].f_A24[0], 1); memcpy(&af_w, &af_wl_P6.v.f_A26[3].f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[3][0] path=P6/S28/A26[3]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P6.f_L27, 1); memcpy(&af_w, &af_wl_P6.v.f_L27, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=P6/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P7, 2); memcpy(&af_w, &af_wl_P7.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=P7/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L30, 8); memcpy(&af_w, &af_wl_P8.v.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=P8/S36/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L31, 4); memcpy(&af_w, &af_wl_P8.v.f_L31, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=P8/S36/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L32, 4); memcpy(&af_w, &af_wl_P8.v.f_L32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=P8/S36/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_L33, 4); memcpy(&af_w, &af_wl_P8.v.f_L33, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=P8/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A35[0], 4); memcpy(&af_w, &af_wl_P8.v.f_A35[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0] path=P8/S36/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A35[1], 4); memcpy(&af_w, &af_wl_P8.v.f_A35[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[1] path=P8/S36/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P8.f_A35[2], 4); memcpy(&af_w, &af_wl_P8.v.f_A35[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[2] path=P8/S36/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P9.f_S38.f_L37, 8); memcpy(&af_w, &af_wl_P9.v.f_S38.f_L37, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=P9/S39/S38/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A41[0], 1); memcpy(&af_w, &af_wl_P10.v.f_S51.f_S44.f_A41[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=P10/S56/S51/S44/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A41[1], 1); memcpy(&af_w, &af_wl_P10.v.f_S51.f_S44.f_A41[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[1] path=P10/S56/S51/S44/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A41[2], 1); memcpy(&af_w, &af_wl_P10.v.f_S51.f_S44.f_A41[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[2] path=P10/S56/S51/S44/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A41[3], 1); memcpy(&af_w, &af_wl_P10.v.f_S51.f_S44.f_A41[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[3] path=P10/S56/S51/S44/A41[3]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A43[0], 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_S44.f_A43[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[0] path=P10/S56/S51/S44/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A43[1], 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_S44.f_A43[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[1] path=P10/S56/S51/S44/A43[1]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A43[2], 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_S44.f_A43[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[2] path=P10/S56/S51/S44/A43[2]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_S44.f_A43[3], 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_S44.f_A43[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[3] path=P10/S56/S51/S44/A43[3]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_L45, 8); memcpy(&af_w, &af_wl_P10.v.f_S51.f_L45, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=P10/S56/S51/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A47[0], 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_A47[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0] path=P10/S56/S51/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A47[1], 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_A47[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1] path=P10/S56/S51/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A47[2], 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_A47[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[2] path=P10/S56/S51/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A47[3], 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_A47[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[3] path=P10/S56/S51/A47[3]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_L48, 4); memcpy(&af_w, &af_wl_P10.v.f_S51.f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=P10/S56/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A50[0], 2); memcpy(&af_w, &af_wl_P10.v.f_S51.f_A50[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[0] path=P10/S56/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A50[1], 2); memcpy(&af_w, &af_wl_P10.v.f_S51.f_A50[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[1] path=P10/S56/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A50[2], 2); memcpy(&af_w, &af_wl_P10.v.f_S51.f_A50[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[2] path=P10/S56/S51/A50[2]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_S51.f_A50[3], 2); memcpy(&af_w, &af_wl_P10.v.f_S51.f_A50[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[3] path=P10/S56/S51/A50[3]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[0].f_A53[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A55[0].f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0][0] path=P10/S56/A55[0]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[0].f_A53[1], 4); memcpy(&af_w, &af_wl_P10.v.f_A55[0].f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0][1] path=P10/S56/A55[0]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[1].f_A53[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A55[1].f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[1][0] path=P10/S56/A55[1]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[1].f_A53[1], 4); memcpy(&af_w, &af_wl_P10.v.f_A55[1].f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[1][1] path=P10/S56/A55[1]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[2].f_A53[0], 4); memcpy(&af_w, &af_wl_P10.v.f_A55[2].f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[2][0] path=P10/S56/A55[2]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P10.f_A55[2].f_A53[1], 4); memcpy(&af_w, &af_wl_P10.v.f_A55[2].f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[2][1] path=P10/S56/A55[2]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L57, 4); memcpy(&af_w, &af_wl_P11.v.f_S62.f_L57, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57 path=P11/S81/S62/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L58, 4); memcpy(&af_w, &af_wl_P11.v.f_S62.f_L58, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=P11/S81/S62/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L59, 8); memcpy(&af_w, &af_wl_P11.v.f_S62.f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=P11/S81/S62/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L60, 8); memcpy(&af_w, &af_wl_P11.v.f_S62.f_L60, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=P11/S81/S62/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S62.f_L61, 4); memcpy(&af_w, &af_wl_P11.v.f_S62.f_L61, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=P11/S81/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A64[0], 8); memcpy(&af_w, &af_wl_P11.v.f_A64[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0] path=P11/S81/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_A64[1], 8); memcpy(&af_w, &af_wl_P11.v.f_A64[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1] path=P11/S81/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_L65, 4); memcpy(&af_w, &af_wl_P11.v.f_L65, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65 path=P11/S81/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_L66, 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_L66, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66 path=P11/S81/S80/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S68.f_L67, 4); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S68.f_L67, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67 path=P11/S81/S80/S68/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_A70[0], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_A70[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69[0] path=P11/S81/S80/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A72[0], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A72[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71[0] path=P11/S81/S80/S78/A72[0]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A72[1], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A72[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71[1] path=P11/S81/S80/S78/A72[1]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A72[2], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A72[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71[2] path=P11/S81/S80/S78/A72[2]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A74[0], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A74[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[0] path=P11/S81/S80/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A74[1], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A74[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[1] path=P11/S81/S80/S78/A74[1]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A74[2], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A74[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[2] path=P11/S81/S80/S78/A74[2]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A74[3], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A74[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[3] path=P11/S81/S80/S78/A74[3]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_L75, 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_L75, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75 path=P11/S81/S80/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A77[0], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A77[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[0] path=P11/S81/S80/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_S78.f_A77[1], 8); memcpy(&af_w, &af_wl_P11.v.f_S80.f_S78.f_A77[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[1] path=P11/S81/S80/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_obs_P11.f_S80.f_L79, 2); memcpy(&af_w, &af_wl_P11.v.f_S80.f_L79, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L79 path=P11/S81/S80/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P0.v, 8); memcpy(&af_w, &af_wp_P0.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L0 path=preserve-closure:P0/L0 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P1.v, 8); memcpy(&af_w, &af_wp_P1.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L1 path=preserve-closure:P1/L1 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_A3[0], 4); memcpy(&af_w, &af_wp_P2.v.f_A3[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L2[0] path=preserve-closure:P2/S15/A3[0]/L2 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S13.f_L4, 2); memcpy(&af_w, &af_wp_P2.v.f_S13.f_L4, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L4 path=preserve-closure:P2/S15/S13/L4 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S13.f_L5, 1); memcpy(&af_w, &af_wp_P2.v.f_S13.f_L5, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L5 path=preserve-closure:P2/S15/S13/L5 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S13.f_S10.f_A7[0], 2); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_A7[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[0] path=preserve-closure:P2/S15/S13/S10/A7[0]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S13.f_S10.f_A7[1], 2); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_A7[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[1] path=preserve-closure:P2/S15/S13/S10/A7[1]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S13.f_S10.f_A7[2], 2); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_A7[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L6[2] path=preserve-closure:P2/S15/S13/S10/A7[2]/L6 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S13.f_S10.f_L8, 1); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_L8, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L8 path=preserve-closure:P2/S15/S13/S10/L8 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S13.f_S10.f_L9, 4); memcpy(&af_w, &af_wp_P2.v.f_S13.f_S10.f_L9, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L9 path=preserve-closure:P2/S15/S13/S10/L9 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_S13.f_A12[0], 8); memcpy(&af_w, &af_wp_P2.v.f_S13.f_A12[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L11[0] path=preserve-closure:P2/S15/S13/A12[0]/L11 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P2.v.f_L14, 4); memcpy(&af_w, &af_wp_P2.v.f_L14, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L14 path=preserve-closure:P2/S15/L14 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A17[0], 8); memcpy(&af_w, &af_wp_P3.v.f_A17[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[0] path=preserve-closure:P3/S18/A17[0]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A17[1], 8); memcpy(&af_w, &af_wp_P3.v.f_A17[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[1] path=preserve-closure:P3/S18/A17[1]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A17[2], 8); memcpy(&af_w, &af_wp_P3.v.f_A17[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[2] path=preserve-closure:P3/S18/A17[2]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P3.v.f_A17[3], 8); memcpy(&af_w, &af_wp_P3.v.f_A17[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L16[3] path=preserve-closure:P3/S18/A17[3]/L16 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P4.v, 8); memcpy(&af_w, &af_wp_P4.v, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L19 path=preserve-closure:P4/L19 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P5.v.f_L20, 4); memcpy(&af_w, &af_wp_P5.v.f_L20, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L20 path=preserve-closure:P5/S21/L20 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L22, 2); memcpy(&af_w, &af_wp_P6.v.f_L22, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L22 path=preserve-closure:P6/S28/L22 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A26[0].f_A24[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A26[0].f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[0][0] path=preserve-closure:P6/S28/A26[0]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A26[1].f_A24[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A26[1].f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[1][0] path=preserve-closure:P6/S28/A26[1]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A26[2].f_A24[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A26[2].f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[2][0] path=preserve-closure:P6/S28/A26[2]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_A26[3].f_A24[0], 1); memcpy(&af_w, &af_wp_P6.v.f_A26[3].f_A24[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L23[3][0] path=preserve-closure:P6/S28/A26[3]/S25/A24[0]/L23 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P6.v.f_L27, 1); memcpy(&af_w, &af_wp_P6.v.f_L27, 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L27 path=preserve-closure:P6/S28/L27 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P7.v, 2); memcpy(&af_w, &af_wp_P7.v, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L29 path=preserve-closure:P7/L29 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L30, 8); memcpy(&af_w, &af_wp_P8.v.f_L30, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L30 path=preserve-closure:P8/S36/L30 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L31, 4); memcpy(&af_w, &af_wp_P8.v.f_L31, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L31 path=preserve-closure:P8/S36/L31 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L32, 4); memcpy(&af_w, &af_wp_P8.v.f_L32, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L32 path=preserve-closure:P8/S36/L32 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_L33, 4); memcpy(&af_w, &af_wp_P8.v.f_L33, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L33 path=preserve-closure:P8/S36/L33 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A35[0], 4); memcpy(&af_w, &af_wp_P8.v.f_A35[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[0] path=preserve-closure:P8/S36/A35[0]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A35[1], 4); memcpy(&af_w, &af_wp_P8.v.f_A35[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[1] path=preserve-closure:P8/S36/A35[1]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P8.v.f_A35[2], 4); memcpy(&af_w, &af_wp_P8.v.f_A35[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L34[2] path=preserve-closure:P8/S36/A35[2]/L34 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P9.v.f_S38.f_L37, 8); memcpy(&af_w, &af_wp_P9.v.f_S38.f_L37, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L37 path=preserve-closure:P9/S39/S38/L37 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_S44.f_A41[0], 1); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A41[0], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[0] path=preserve-closure:P10/S56/S51/S44/A41[0]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_S44.f_A41[1], 1); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A41[1], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[1] path=preserve-closure:P10/S56/S51/S44/A41[1]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_S44.f_A41[2], 1); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A41[2], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[2] path=preserve-closure:P10/S56/S51/S44/A41[2]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_S44.f_A41[3], 1); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A41[3], 1); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L40[3] path=preserve-closure:P10/S56/S51/S44/A41[3]/L40 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_S44.f_A43[0], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A43[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[0] path=preserve-closure:P10/S56/S51/S44/A43[0]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_S44.f_A43[1], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A43[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[1] path=preserve-closure:P10/S56/S51/S44/A43[1]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_S44.f_A43[2], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A43[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[2] path=preserve-closure:P10/S56/S51/S44/A43[2]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_S44.f_A43[3], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_S44.f_A43[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L42[3] path=preserve-closure:P10/S56/S51/S44/A43[3]/L42 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_L45, 8); memcpy(&af_w, &af_wp_P10.v.f_S51.f_L45, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L45 path=preserve-closure:P10/S56/S51/L45 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_A47[0], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A47[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[0] path=preserve-closure:P10/S56/S51/A47[0]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_A47[1], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A47[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[1] path=preserve-closure:P10/S56/S51/A47[1]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_A47[2], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A47[2], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[2] path=preserve-closure:P10/S56/S51/A47[2]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_A47[3], 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A47[3], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L46[3] path=preserve-closure:P10/S56/S51/A47[3]/L46 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_L48, 4); memcpy(&af_w, &af_wp_P10.v.f_S51.f_L48, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L48 path=preserve-closure:P10/S56/S51/L48 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_A50[0], 2); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A50[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[0] path=preserve-closure:P10/S56/S51/A50[0]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_A50[1], 2); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A50[1], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[1] path=preserve-closure:P10/S56/S51/A50[1]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_A50[2], 2); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A50[2], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[2] path=preserve-closure:P10/S56/S51/A50[2]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_S51.f_A50[3], 2); memcpy(&af_w, &af_wp_P10.v.f_S51.f_A50[3], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L49[3] path=preserve-closure:P10/S56/S51/A50[3]/L49 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A55[0].f_A53[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[0].f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0][0] path=preserve-closure:P10/S56/A55[0]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A55[0].f_A53[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[0].f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[0][1] path=preserve-closure:P10/S56/A55[0]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A55[1].f_A53[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[1].f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[1][0] path=preserve-closure:P10/S56/A55[1]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A55[1].f_A53[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[1].f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[1][1] path=preserve-closure:P10/S56/A55[1]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A55[2].f_A53[0], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[2].f_A53[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[2][0] path=preserve-closure:P10/S56/A55[2]/S54/A53[0]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P10.v.f_A55[2].f_A53[1], 4); memcpy(&af_w, &af_wp_P10.v.f_A55[2].f_A53[1], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L52[2][1] path=preserve-closure:P10/S56/A55[2]/S54/A53[1]/L52 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S62.f_L57, 4); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L57, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L57 path=preserve-closure:P11/S81/S62/L57 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S62.f_L58, 4); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L58, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L58 path=preserve-closure:P11/S81/S62/L58 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S62.f_L59, 8); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L59, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L59 path=preserve-closure:P11/S81/S62/L59 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S62.f_L60, 8); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L60, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L60 path=preserve-closure:P11/S81/S62/L60 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S62.f_L61, 4); memcpy(&af_w, &af_wp_P11.v.f_S62.f_L61, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L61 path=preserve-closure:P11/S81/S62/L61 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_A64[0], 8); memcpy(&af_w, &af_wp_P11.v.f_A64[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[0] path=preserve-closure:P11/S81/A64[0]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_A64[1], 8); memcpy(&af_w, &af_wp_P11.v.f_A64[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L63[1] path=preserve-closure:P11/S81/A64[1]/L63 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_L65, 4); memcpy(&af_w, &af_wp_P11.v.f_L65, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L65 path=preserve-closure:P11/S81/L65 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_L66, 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_L66, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L66 path=preserve-closure:P11/S81/S80/L66 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S68.f_L67, 4); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S68.f_L67, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L67 path=preserve-closure:P11/S81/S80/S68/L67 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_A70[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_A70[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L69[0] path=preserve-closure:P11/S81/S80/A70[0]/L69 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A72[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A72[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71[0] path=preserve-closure:P11/S81/S80/S78/A72[0]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A72[1], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A72[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71[1] path=preserve-closure:P11/S81/S80/S78/A72[1]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A72[2], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A72[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L71[2] path=preserve-closure:P11/S81/S80/S78/A72[2]/L71 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A74[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A74[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[0] path=preserve-closure:P11/S81/S80/S78/A74[0]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A74[1], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A74[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[1] path=preserve-closure:P11/S81/S80/S78/A74[1]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A74[2], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A74[2], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[2] path=preserve-closure:P11/S81/S80/S78/A74[2]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A74[3], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A74[3], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L73[3] path=preserve-closure:P11/S81/S80/S78/A74[3]/L73 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_L75, 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_L75, 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L75 path=preserve-closure:P11/S81/S80/S78/L75 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A77[0], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A77[0], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[0] path=preserve-closure:P11/S81/S80/S78/A77[0]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_S78.f_A77[1], 8); memcpy(&af_w, &af_wp_P11.v.f_S80.f_S78.f_A77[1], 8); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L76[1] path=preserve-closure:P11/S81/S80/S78/A77[1]/L76 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_wl_P11.v.f_S80.f_L79, 2); memcpy(&af_w, &af_wp_P11.v.f_S80.f_L79, 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=arg dir=closure id=L79 path=preserve-closure:P11/S81/S80/L79 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A83[0], 4); memcpy(&af_w, &af_exp.f_A83[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L82[0] path=RET/S93/A83[0]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A85[0], 4); memcpy(&af_w, &af_exp.f_A85[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L84[0] path=RET/S93/A85[0]/L84 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_L86, 4); memcpy(&af_w, &af_exp.f_L86, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L86 path=RET/S93/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A88[0], 4); memcpy(&af_w, &af_exp.f_A88[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L87[0] path=RET/S93/A88[0]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A90[0], 4); memcpy(&af_w, &af_exp.f_A90[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L89[0] path=RET/S93/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_cl.v.f_A92[0], 2); memcpy(&af_w, &af_exp.f_A92[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=closure id=L91[0] path=RET/S93/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A83[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A83[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L82[0] path=cross:RET/S93/A83[0]/L82 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A85[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A85[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L84[0] path=cross:RET/S93/A85[0]/L84 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_L86, 4); memcpy(&af_w, &af_rc_cl.v.f_L86, 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L86 path=cross:RET/S93/L86 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A88[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A88[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L87[0] path=cross:RET/S93/A88[0]/L87 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A90[0], 4); memcpy(&af_w, &af_rc_cl.v.f_A90[0], 4); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L89[0] path=cross:RET/S93/A90[0]/L89 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    do { uint64_t af_g = 0, af_w = 0; memcpy(&af_g, &af_rc_call.v.f_A92[0], 2); memcpy(&af_w, &af_rc_cl.v.f_A92[0], 2); ++n_clo;
      if (af_g != af_w) printf("AFDIFF category=ret dir=both id=L91[0] path=cross:RET/S93/A92[0]/L91 want=%016llx got=%016llx\n", (unsigned long long)af_w, (unsigned long long)af_g);
    } while (0);
    printf("AFOKDIR dir=call checks=%u\n", n_call);
    printf("AFOKDIR dir=closure checks=%u\n", n_clo);
    printf("AFDONE checks=%u\n", n_call + n_clo + n_direct);
    ffi_closure_free(af_cl);
    return 0;
}
