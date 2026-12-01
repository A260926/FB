/*
** cce_gen.c - C bitstream generator for the CCE decode tests.
**
** This file is #included by tests/cce_decode.c (it is not compiled
** separately, per the task layout).  It builds small but real AAC-LC raw
** access units with ordinary SCE/CPE elements (including MS and TNS) and
** coupling channel elements following the restricted CCE subset implemented
** in libfaad.  All spectral payloads use codebook 1's canonical five-bit
** word 10000 which decodes to the quad (1,0,0,0); short frames emit one such
** vector per short window group.
*/

#ifndef CCE_GEN_C
#define CCE_GEN_C

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

/* The scalefactor Huffman tree table from the library, used to encode the
 * gain delta symbols exactly the way the decoder reads them. */
#include "codebook/hcb_sf.h"

#define CCE_GEN_AU_CAP   768
#define CCE_GEN_MAX_AUS  64

/* ---- bit writer (MSB first) ---- */

typedef struct
{
    unsigned char *p;
    size_t cap;
    unsigned nb; /* bits written */
} cce_bw;

static void bw_init(cce_bw *w, unsigned char *p, size_t cap)
{
    memset(p, 0, cap);
    w->p = p;
    w->cap = cap;
    w->nb = 0;
}

static void bw_put(cce_bw *w, unsigned v, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++)
    {
        unsigned bit = (v >> (n - 1 - i)) & 1u;
        unsigned pos = w->nb + i;
        size_t byte = pos >> 3;
        unsigned shift = 7 - (pos & 7u);
        if (byte < w->cap)
            w->p[byte] |= (unsigned char)(bit << shift);
    }
    w->nb += n;
}

static void bw_align(cce_bw *w)
{
    unsigned rem = w->nb & 7u;
    if (rem)
        bw_put(w, 0, 8 - rem);
}

static size_t bw_bytes(const cce_bw *w)
{
    return (size_t)((w->nb + 7) >> 3);
}

/* ---- scalefactor Huffman encoder (walk hcb_sf decode tree) ---- */

static int sf_tree_walk(unsigned off, unsigned want, unsigned code,
                        unsigned depth, unsigned *out_code, unsigned *out_len)
{
    if (hcb_sf[off][1] == 0)
    {
        if ((unsigned)hcb_sf[off][0] == want)
        {
            *out_code = code;
            *out_len = depth;
            return 1;
        }
        return 0;
    }
    if (sf_tree_walk(off + (unsigned)hcb_sf[off][0], want, (code << 1) | 0u,
                     depth + 1, out_code, out_len))
        return 1;
    if (sf_tree_walk(off + (unsigned)hcb_sf[off][1], want, (code << 1) | 1u,
                     depth + 1, out_code, out_len))
        return 1;
    return 0;
}

/* Encode a scalefactor/gain delta d: transmitted symbol is 60 + d. */
static int cce_gen_sf_error;

static void cce_gen_reset_errors(void)
{
    cce_gen_sf_error = 0;
}

static int cce_gen_failed(void)
{
    return cce_gen_sf_error;
}

static void bw_sf_delta(cce_bw *w, int d)
{
    unsigned code = 0, len = 0;
    if (!sf_tree_walk(0, (unsigned)(60 + d), 0, 0, &code, &len))
    {
        /* Every delta used by the tests must exist in the Huffman tree. */
        cce_gen_sf_error = 1;
        bw_put(w, 0, 1);
        return;
    }
    bw_put(w, code, len);
}

/* The CCE gain multiplier for scale s and delta d:
 * 2 ** (-d * 2**s / 8). */
static double cce_gain(double scale, int d)
{
    return pow(2.0, -((double)d) * ldexp(1.0, (int)scale) / 8.0);
}

/* ---- AudioSpecificConfig builders ---- */

static size_t cce_asc_simple(unsigned char *out, unsigned rate_idx,
                            unsigned char channel_config)
{
    unsigned char buf[32];
    cce_bw w;
    bw_init(&w, buf, sizeof(buf));
    bw_put(&w, 2, 5);            /* audioObjectType = AAC-LC */
    bw_put(&w, rate_idx, 4);    /* samplingFrequencyIndex (4=44.1k, 3=48k) */
    bw_put(&w, channel_config, 4);
    bw_put(&w, 0, 1);           /* frameLengthFlag = 1024 */
    bw_put(&w, 0, 1);           /* dependsOnCoreCoder */
    bw_put(&w, 0, 1);           /* extensionFlag */
    memcpy(out, buf, bw_bytes(&w));
    return bw_bytes(&w);
}

typedef struct
{
    struct { unsigned char is_cpe; unsigned char tag; } front[16];
    int n_front;
    struct { unsigned char is_cpe; unsigned char tag; } side[16];
    int n_side;
    struct { unsigned char is_cpe; unsigned char tag; } back[16];
    int n_back;
    unsigned char lfe_tag[16];
    int n_lfe;
} cce_pce_cfg;

/* ASC with channelConfiguration == 0 and an embedded program_config_element. */
static size_t cce_asc_pce(unsigned char *out, unsigned rate_idx,
                          const cce_pce_cfg *p)
{
    unsigned char buf[128];
    cce_bw w;
    int i;
    bw_init(&w, buf, sizeof(buf));
    bw_put(&w, 2, 5);
    bw_put(&w, rate_idx, 4);
    bw_put(&w, 0, 4);           /* channelConfiguration = 0 -> PCE */
    bw_put(&w, 0, 1);           /* frameLengthFlag */
    bw_put(&w, 0, 1);           /* dependsOnCoreCoder */
    bw_put(&w, 0, 1);           /* extensionFlag */

    /* program_config_element() */
    bw_put(&w, 0, 4);           /* element_instance_tag */
    bw_put(&w, 2, 2);           /* object_type = LC */
    bw_put(&w, rate_idx, 4);   /* sf_index */
    bw_put(&w, (unsigned)p->n_front, 4);
    bw_put(&w, (unsigned)p->n_side, 4);
    bw_put(&w, (unsigned)p->n_back, 4);
    bw_put(&w, (unsigned)p->n_lfe, 2);
    bw_put(&w, 0, 3);           /* num_assoc_data_elements */
    bw_put(&w, 0, 4);           /* num_valid_cc_elements */
    bw_put(&w, 0, 1);           /* mono_mixdown_present */
    bw_put(&w, 0, 1);           /* stereo_mixdown_present */
    bw_put(&w, 0, 1);           /* matrix_mixdown_idx_present */

    for (i = 0; i < p->n_front; i++)
    {
        bw_put(&w, p->front[i].is_cpe, 1);
        bw_put(&w, p->front[i].tag, 4);
    }
    for (i = 0; i < p->n_side; i++)
    {
        bw_put(&w, p->side[i].is_cpe, 1);
        bw_put(&w, p->side[i].tag, 4);
    }
    for (i = 0; i < p->n_back; i++)
    {
        bw_put(&w, p->back[i].is_cpe, 1);
        bw_put(&w, p->back[i].tag, 4);
    }
    for (i = 0; i < p->n_lfe; i++)
        bw_put(&w, p->lfe_tag[i], 4);

    bw_align(&w);               /* byte_align() inside PCE */
    bw_put(&w, 0, 8);           /* comment_field_bytes */

    memcpy(out, buf, bw_bytes(&w));
    return bw_bytes(&w);
}

/* ---- individual_channel_stream payload pieces ---- */

typedef struct
{
    unsigned char wseq;     /* 0 long, 1 start, 2 eight-short, 3 stop */
    unsigned char shape;    /* window_shape (0 sine) */
    unsigned char gain;     /* global_gain */
    unsigned char tns;      /* emit simple order-1 TNS on a long window */
    unsigned char tns_len;  /* TNS length in SWBs (41 for 44.1 long) */
    int sf_d;               /* delta of the single spectral sfb scalefactor */
} cce_ics_cfg;

/* ics_info() plus everything up to the spectral data, for max_sfb == 1. */
static void bw_ics_info(cce_bw *w, const cce_ics_cfg *c)
{
    bw_put(w, 0, 1);                        /* ics_reserved_bit */
    bw_put(w, c->wseq, 2);                  /* window_sequence */
    bw_put(w, c->shape, 1);                 /* window_shape */
    if (c->wseq == 2)
    {
        bw_put(w, 1, 4);                    /* max_sfb = 1 (short) */
        bw_put(w, 0, 7);                    /* scale_factor_grouping = 0: 8 groups */
        /* EIGHT_SHORT has no predictor_data_present bit. */
    }
    else
    {
        bw_put(w, 1, 6);                    /* max_sfb = 1 (long) */
        bw_put(w, 0, 1);                    /* predictor_data_present */
    }
}

/* section_data + scale_factor_data + pulse/tns/gain flags + spectral data,
 * i.e. everything after ics_info().  Assumes max_sfb == 1. */
static void bw_ics_rest(cce_bw *w, const cce_ics_cfg *c)
{
    int g;

    if (c->wseq == 2)
    {
        /* section_data: 8 window groups, one cb=1 section of length 1 */
        for (g = 0; g < 8; g++)
        {
            bw_put(w, 1, 4);                /* sect_cb = codebook 1 */
            bw_put(w, 1, 3);                /* sect_len_incr = 1 (short, 3 bits) */
        }
        /* scale_factor_data: one Huffman delta per group */
        for (g = 0; g < 8; g++)
            bw_sf_delta(w, c->sf_d);
    }
    else
    {
        /* section_data: one cb=1 section of length max_sfb == 1 */
        bw_put(w, 1, 4);                    /* sect_cb */
        bw_put(w, 1, 5);                    /* sect_len_incr = 1 (long, 5 bits) */
        /* scale_factor_data: one Huffman delta */
        bw_sf_delta(w, c->sf_d);
    }

    bw_put(w, 0, 1);                        /* pulse_data_present */

    if (c->tns && c->wseq != 2)
    {
        /* Minimal valid long-window TNS: one filter, order 1, coef index 1
         * of the 3-bit signed table (0.4338837391), forward direction,
         * length covering the whole max_sfb=1 band range. */
        bw_put(w, 1, 1);                    /* tns_data_present */
        bw_put(w, 1, 2);                    /* n_filt[0] = 1 */
        bw_put(w, 0, 1);                    /* coef_res = 0 -> 3 coef bits */
        bw_put(w, c->tns_len, 6);           /* length */
        bw_put(w, 1, 5);                    /* order = 1 */
        bw_put(w, 0, 1);                    /* direction = forward */
        bw_put(w, 0, 1);                    /* coef_compress = 0 */
        bw_put(w, 1, 3);                    /* coef[0] = 1 */
    }
    else
    {
        bw_put(w, 0, 1);                    /* tns_data_present */
    }

    bw_put(w, 0, 1);                        /* gain_control_data_present */

    /* spectral_data: codebook 1 word 10000 == quad (1,0,0,0), no sign bits
     * for codebook 1 (values live in the second-stage table). */
    if (c->wseq == 2)
    {
        for (g = 0; g < 8; g++)
            bw_put(w, 16, 5);
    }
    else
    {
        bw_put(w, 16, 5);
    }
}

/* One individual_channel_stream body for a non-common (SCE/CCE) element:
 * global_gain followed by the full ics_info and the rest. */
static void bw_ics_full(cce_bw *w, const cce_ics_cfg *c)
{
    bw_put(w, c->gain, 8);                  /* global_gain */
    bw_ics_info(w, c);
    bw_ics_rest(w, c);
}

/* One channel stream inside a common-window CPE: global_gain plus the
 * section/scalefactor/.../spectral part (ics_info is shared). */
static void bw_ics_channel(cce_bw *w, const cce_ics_cfg *c)
{
    bw_put(w, c->gain, 8);                  /* global_gain */
    bw_ics_rest(w, c);
}

/* ---- syntax element builders ---- */

static void bw_sce(cce_bw *w, unsigned char tag, const cce_ics_cfg *c)
{
    bw_put(w, 0x0 /* ID_SCE */, 3);
    bw_put(w, tag, 4);
    bw_ics_full(w, c);
}

typedef struct
{
    unsigned char tag;
    unsigned char ms;          /* ms_mask_present: 0 or 1 */
    unsigned char ms_used;     /* ms_used[0][0] when ms == 1 */
    const cce_ics_cfg *c1;     /* first channel (mid when MS) */
    const cce_ics_cfg *c2;     /* second channel (side when MS) */
} cce_cpe_cfg;

/* Common-window CPE with two full channel streams. */
static void bw_cpe(cce_bw *w, const cce_cpe_cfg *p)
{
    bw_put(w, 0x1 /* ID_CPE */, 3);
    bw_put(w, p->tag, 4);
    bw_put(w, 1, 1);                        /* common_window = 1 */
    bw_ics_info(w, p->c1);
    bw_put(w, p->ms ? 1u : 0u, 2);         /* ms_mask_present */
    if (p->ms == 1)
        bw_put(w, p->ms_used, 1);          /* one group x max_sfb=1 */
    bw_ics_channel(w, p->c1);             /* channel 1 (its own global gain) */
    bw_ics_channel(w, p->c2);             /* channel 2 */
}

typedef struct
{
    unsigned char is_cpe;
    unsigned char tag;
    unsigned char cc_l;   /* only used when is_cpe */
    unsigned char cc_r;   /* only used when is_cpe */
} cce_target;

/* Build one supported CCE.  gain_d[] holds the delta for every gain
 * contribution after the implicit first one, in flattened target order. */
static void bw_cce(cce_bw *w, unsigned char tag, unsigned char scale,
                   const cce_target *targets, int n_targets,
                   const cce_ics_cfg *c, const int *gain_d)
{
    int i, k, gcount = 0; /* total gain contributions (flattened plan) */

    bw_put(w, 0x2 /* ID_CCE */, 3);
    bw_put(w, tag, 4);
    bw_put(w, 1, 1);                    /* ind_sw_cce_flag = 1 */
    bw_put(w, (unsigned)(n_targets - 1), 3); /* num_coupled_elements */

    for (i = 0; i < n_targets; i++)
    {
        bw_put(w, targets[i].is_cpe, 1);
        bw_put(w, targets[i].tag, 4);
        if (targets[i].is_cpe)
        {
            bw_put(w, targets[i].cc_l, 1);
            bw_put(w, targets[i].cc_r, 1);
            /* 11 yields two ordered contributions (left, right); every other
             * CPE mode (10/01/00) yields one. */
            gcount += ((targets[i].cc_l && targets[i].cc_r) ? 2 : 1);
        }
        else
        {
            gcount += 1;
        }
    }

    bw_put(w, 1, 1);                    /* cc_domain = 1 */
    bw_put(w, 0, 1);                    /* gain_element_sign = 0 */
    bw_put(w, scale, 2);                /* gain_element_scale */

    bw_ics_full(w, c);                  /* CCE own spectral stream */

    /* Contribution 0 is the implicit gain 1; each later contribution gets
     * one scalefactor Huffman delta. */
    for (k = 0; k < gcount - 1; k++)
        bw_sf_delta(w, gain_d[k]);
}

/* Minimal CCE header used by the unsupported-form / duplicate-tag error
 * cases.  The decoder rejects these before parsing the CCE body. */
static void bw_cce_header_raw(cce_bw *w, unsigned char tag,
                              unsigned char ind_sw, unsigned char domain,
                              unsigned char sign, unsigned char scale,
                              const cce_target *targets, int n_targets)
{
    int i;
    bw_put(w, 0x2, 3);
    bw_put(w, tag, 4);
    bw_put(w, ind_sw, 1);
    bw_put(w, (unsigned)(n_targets - 1), 3);
    for (i = 0; i < n_targets; i++)
    {
        bw_put(w, targets[i].is_cpe, 1);
        bw_put(w, targets[i].tag, 4);
        if (targets[i].is_cpe)
        {
            bw_put(w, targets[i].cc_l, 1);
            bw_put(w, targets[i].cc_r, 1);
        }
    }
    bw_put(w, domain, 1);
    bw_put(w, sign, 1);
    bw_put(w, scale, 2);
}

static void bw_end(cce_bw *w)
{
    bw_put(w, 0x7 /* ID_END */, 3);
}

/* ---- whole AU / stream containers ---- */

typedef struct
{
    unsigned char b[CCE_GEN_AU_CAP];
    size_t n;
} cce_au;

typedef struct
{
    cce_au au[CCE_GEN_MAX_AUS];
    int n;
} cce_stream;

static void au_begin(cce_au *a)
{
    memset(a->b, 0, sizeof(a->b));
    a->n = 0;
}

static void au_finish(cce_au *a, const cce_bw *w)
{
    a->n = bw_bytes(w);
}

static void stream_init(cce_stream *s)
{
    memset(s, 0, sizeof(*s));
    s->n = 0;
}

/* Begin building AU index f of a stream; returns the writer. */
static cce_bw *stream_au(cce_stream *s, int f)
{
    static cce_bw w; /* builders are used sequentially, never nested */
    au_begin(&s->au[f]);
    bw_init(&w, s->au[f].b, CCE_GEN_AU_CAP);
    if (f + 1 > s->n)
        s->n = f + 1;
    return &w;
}

static void stream_au_end(cce_stream *s, int f, cce_bw *w)
{
    au_finish(&s->au[f], w);
}

#endif /* CCE_GEN_C */
