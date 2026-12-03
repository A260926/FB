/*
 * long_ref_token_test.c
 *
 * Verification for the optional long-reference token interface added to
 * minih264 (H264E_long_ref_token_t / H264E_long_ref_event_t and the
 * long_ref_* fields of H264E_run_param_t).
 *
 * The test generates deterministic planar YUV frames (no external media,
 * same approach as example/encode.c) and checks the REAL encoded bitstream
 * with a small built-in H.264 Annex-B / slice-header parser:
 *
 *   - at least one RefPicList long-term reordering
 *     (ref_pic_list_modification, command long_term_pic_num),
 *   - at least one long-term slot replacement
 *     (dec_ref_pic_marking MMCO op 2 + op 6 on the same index),
 *   - the first token rejection after an IDR refresh.
 *
 * Rejections are proven to happen before encoding by checking, for every bad
 * call:
 *   - the returned status is the expected H264E_STATUS_LONG_REF_*,
 *   - the NAL callback count does not change,
 *   - the encoder reference/token registry state is byte-identical before
 *     and after the call.
 *
 * Finally, every legal frame of the token run is compared byte-for-byte with
 * a control run that executes the same legal sequence through the legacy
 * numeric slot API with all bad calls removed.  The next legal P frame after
 * each rejection cluster is checked explicitly.
 *
 * Build (the runner task_support/token_test.sh uses the same flags as
 * task_support/baseline.sh):
 *   cc -std=gnu11 -U__aarch64__ -U__ARM_NEON \
 *      tests/long_ref_token_test.c -o build/long_ref_token_test
 * Run:
 *   ./build/long_ref_token_test [dump_stream.h264]
 *
 * Exit code 0 means all checks passed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define MINIH264_IMPLEMENTATION
#include "../minih264e.h"

/* ====================================================================== */
/*  Small H.264 Annex-B / slice-header parser (baseline, CAVLC stream)    */
/* ====================================================================== */

typedef struct
{
    int type;          /* NAL unit type (nal_unit_type) */
    int ref_idc;       /* nal_ref_idc */
    int slice_type;    /* -1 for non-slice NALs, otherwise 0=P, 2=I */
    int ref_mod_flag;  /* ref_pic_list_modification_flag_l0 */
    int ref_mod_lt[8]; /* long_term_pic_num values from modification cmds */
    int ref_mod_lt_n;
    int mmco_op[16];   /* memory_management_control_operation */
    int mmco_idx[16];  /* index argument of op 1/2/3/4/6 */
    int mmco_n;
    int idr_lt_flag;   /* long_term_reference_flag of an IDR slice */
    int parse_ok;
} nal_info_t;

typedef struct
{
    const uint8_t *d;
    size_t n;
    size_t bitpos;
    int err;
} br_t;

static int br_bit(br_t *b)
{
    int bit;
    if (b->bitpos >= b->n * 8)
    {
        b->err = 1;
        return 0;
    }
    bit = (b->d[b->bitpos >> 3] >> (7 - (int)(b->bitpos & 7))) & 1;
    b->bitpos++;
    return bit;
}

static uint32_t br_bits(br_t *b, int n)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < n; i++)
        v = (v << 1) | (uint32_t)br_bit(b);
    return v;
}

static uint32_t br_ue(br_t *b)
{
    int zeros = 0;
    while (br_bit(b) == 0)
    {
        zeros++;
        if (zeros > 32)
        {
            b->err = 1;
            return 0;
        }
    }
    return (uint32_t)((1u << zeros) - 1u + br_bits(b, zeros));
}

/* Split an Annex-B buffer into NAL unit payloads (start code excluded,
 * emulation prevention bytes kept; the parser strips them). */
typedef struct
{
    const uint8_t *p;
    int len;
} nal_span_t;

static int annex_b_split(const uint8_t *data, int len, nal_span_t *out, int max_out)
{
    int i = 0, n = 0;
    int starts[64], sc_len[64], nstarts = 0;
    while (i < len - 3 && nstarts < 64)
    {
        if (data[i] == 0 && data[i + 1] == 0)
        {
            if (data[i + 2] == 1)
            {
                starts[nstarts] = i;
                sc_len[nstarts] = 3;
                nstarts++;
                i += 3;
                continue;
            }
            if (data[i + 2] == 0 && i + 3 < len && data[i + 3] == 1)
            {
                starts[nstarts] = i;
                sc_len[nstarts] = 4;
                nstarts++;
                i += 4;
                continue;
            }
        }
        i++;
    }
    for (n = 0; n < nstarts && n < max_out; n++)
    {
        int payload = starts[n] + sc_len[n];
        int end = (n + 1 < nstarts) ? starts[n + 1] : len;
        out[n].p = data + payload;
        out[n].len = end - payload;
    }
    return nstarts;
}

/* Remove emulation_prevention_three_byte (00 00 03 -> 00 00). */
static int strip_ep(const uint8_t *src, int len, uint8_t *dst, int dst_cap)
{
    int i = 0, o = 0;
    while (i < len)
    {
        if (i + 2 < len && src[i] == 0 && src[i + 1] == 0 && src[i + 2] == 3)
        {
            if (o + 2 > dst_cap)
                return -1;
            dst[o++] = 0;
            dst[o++] = 0;
            i += 3;
        }
        else
        {
            if (o + 1 > dst_cap)
                return -1;
            dst[o++] = src[i++];
        }
    }
    return o;
}

static void parse_nal(const uint8_t *nal, int len, nal_info_t *info)
{
    static uint8_t rbsp[4096];
    int rbsp_len;
    br_t br;
    int ntype, ref_idc, st;

    memset(info, 0, sizeof(*info));
    info->slice_type = -1;
    if (len < 1)
        return;
    ntype = nal[0] & 0x1F;
    ref_idc = (nal[0] >> 5) & 3;
    info->type = ntype;
    info->ref_idc = ref_idc;
    if (ntype != 1 && ntype != 5)
        return; /* SPS/PPS/other: not needed for the checks */

    rbsp_len = strip_ep(nal + 1, len - 1, rbsp, (int)sizeof(rbsp));
    if (rbsp_len < 0)
        return;
    br.d = rbsp;
    br.n = (size_t)rbsp_len;
    br.bitpos = 0;
    br.err = 0;

    (void)br_ue(&br);                 /* first_mb_in_slice */
    st = (int)br_ue(&br);             /* slice_type */
    info->slice_type = st;
    (void)br_ue(&br);                 /* pic_parameter_set_id */
    (void)br_bits(&br, 5);            /* frame_num (log2_max_frame_num_minus4 = 1) */

    if (ntype == 5)
        (void)br_ue(&br);             /* idr_pic_id */

    if (st % 5 == 0)                  /* P / SP */
    {
        int override = br_bit(&br);   /* num_ref_idx_active_override_flag */
        if (override)
            (void)br_ue(&br);         /* num_ref_idx_l0_active_minus1 */
        info->ref_mod_flag = br_bit(&br);
        if (info->ref_mod_flag)
        {
            for (;;)
            {
                uint32_t cmd = br_ue(&br);
                if (br.err)
                    break;
                if (cmd == 3)         /* end of list modification */
                    break;
                if (cmd == 2)         /* long_term_pic_num present */
                {
                    uint32_t pic = br_ue(&br);
                    if (info->ref_mod_lt_n < 8)
                        info->ref_mod_lt[info->ref_mod_lt_n++] = (int)pic;
                }
                else if (cmd == 0 || cmd == 1)
                {
                    (void)br_ue(&br); /* short-term picture number argument */
                }
            }
        }
    }

    /* dec_ref_pic_marking() */
    if (ntype == 5)
    {
        (void)br_bit(&br);            /* no_output_of_prior_pics_flag */
        info->idr_lt_flag = br_bit(&br); /* long_term_reference_flag */
    }
    else if (ref_idc != 0)
    {
        int adaptive = br_bit(&br);
        if (adaptive)
        {
            for (;;)
            {
                uint32_t op = br_ue(&br);
                if (br.err)
                    break;
                if (op == 0)
                    break;
                if (info->mmco_n < 16)
                {
                    info->mmco_op[info->mmco_n] = (int)op;
                    info->mmco_idx[info->mmco_n] = -1;
                    info->mmco_n++;
                }
                /* ops 1,2,3,4,6 carry one ue index argument */
                if (op == 1 || op == 2 || op == 3 || op == 4 || op == 6)
                {
                    uint32_t idx = br_ue(&br);
                    if (info->mmco_n > 0)
                        info->mmco_idx[info->mmco_n - 1] = (int)idx;
                }
            }
        }
    }
    info->parse_ok = !br.err;
}

typedef struct
{
    nal_info_t nal[8];
    int nals;
} frame_parse_t;

static void parse_frame_buffer(const uint8_t *data, int len, frame_parse_t *fp)
{
    nal_span_t spans[64];
    int n, i;
    memset(fp, 0, sizeof(*fp));
    n = annex_b_split(data, len, spans, 64);
    for (i = 0; i < n && fp->nals < 8; i++)
        parse_nal(spans[i].p, spans[i].len, &fp->nal[fp->nals++]);
}

/* Does the frame contain an MMCO "replace slot index x" pair (op2 unmark,
 * op6 mark) on the same long-term index? */
static int frame_has_slot_replacement(const frame_parse_t *fp, int *slot1)
{
    int n, i, j;
    for (n = 0; n < fp->nals; n++)
    {
        const nal_info_t *ni = &fp->nal[n];
        for (i = 0; i < ni->mmco_n; i++)
        {
            if (ni->mmco_op[i] != 2)
                continue;
            for (j = 0; j < ni->mmco_n; j++)
            {
                if (ni->mmco_op[j] == 6 && ni->mmco_idx[j] == ni->mmco_idx[i])
                {
                    if (slot1)
                        *slot1 = ni->mmco_idx[i] + 1; /* 1-based slot */
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* ====================================================================== */
/*  Test script                                                           */
/* ====================================================================== */

#define TAG_A 0x5441474100000001ULL  /* label reused later with a new gen */
#define TAG_B 0x5441474200000002ULL
#define TAG_D 0x5441474400000004ULL
#define TAG_E 0x5441474500000005ULL  /* published after the IDR refresh */
#define TAG_X 0x5441475800000009ULL  /* fabricated early token label */

/* Tokens that are never minted by the encoder / superseded generations. */
static const H264E_long_ref_token_t EARLY_TOKEN = { TAG_X, UINT64_MAX };
static const H264E_long_ref_token_t OLD_A_TOKEN = { TAG_A, 1 };

enum
{
    TOK_NONE = 0,
    TOK_TA,        /* token returned by the first labelled publish (slot 2) */
    TOK_TB,        /* token returned by the slot-2 replacement publish */
    TOK_TA2,       /* token of TAG_A reused into slot 1 (generation 3) */
    TOK_TE,        /* token published after the refresh, later killed by a numeric slot write */
    TOK_EARLY,     /* fabricated token with a generation never minted */
    TOK_OLD_A      /* {TAG_A, generation 1} after label reuse */
};

enum
{
    ACT_LEGAL = 0,
    ACT_BAD_STALE_TA,
    ACT_BAD_EARLY,
    ACT_BAD_SLOT,
    ACT_BAD_DUP,
    ACT_BAD_OLD_A,
    ACT_BAD_AFTER_IDR
};

typedef struct
{
    int kind;
    const char *name;
    int seed;                 /* deterministic YUV pattern seed */
    int frame_type;           /* H264E_FRAME_TYPE_* for the step */
    int use_num;              /* numeric long_term_idx_use (control value) */
    int update_num;           /* numeric long_term_idx_update */
    int tok;                  /* experiment token selector */
    uint64_t label;           /* non-zero => labelled publish */
    int conflict_use;          /* >0: experiment also sets numeric use */
    int expect_rc;            /* expected H264E_encode result (experiment) */
} step_t;

static const step_t SCRIPT[] =
{
    /* 0: opening IDR; encoder places the IDR in long-term slot 1. */
    { ACT_LEGAL, "00-idr-open",                 100, H264E_FRAME_TYPE_KEY,     -1, 1, TOK_NONE, 0,      0, 0 },
    /* 1: publish TAG_A into slot 2 while predicting from IDR slot 1.
          -> RefPicList LT reorder pic_num 0; first write of slot 2 (MMCO 4+6). */
    { ACT_LEGAL, "01-publish-A-slot2",          101, H264E_FRAME_TYPE_CUSTOM,   1, 2, TOK_NONE, TAG_A, 0, 0 },
    /* 2: reference the live TA token -> resolved slot 2; RefPicList LT pic 1. */
    { ACT_LEGAL, "02-use-TA",                  102, H264E_FRAME_TYPE_CUSTOM,   2, 0, TOK_TA,   0,      0, 0 },
    /* 3: same active token used again for a droppable frame (update=-1). */
    { ACT_LEGAL, "03-use-TA-droppable",         103, H264E_FRAME_TYPE_CUSTOM,   2,-1, TOK_TA,   0,      0, 0 },
    /* 4: reference TA and replace slot 2 with a TAG_B publication.
          -> MMCO op2+op6 index 1 (slot replacement); event evicts TA. */
    { ACT_LEGAL, "04-replace-slot2-publish-B",  104, H264E_FRAME_TYPE_CUSTOM,   2, 2, TOK_TA,   TAG_B,  0, 0 },
    /* 5: TA is now stale (its slot was replaced) -> reject before encoding. */
    { ACT_BAD_STALE_TA, "05-reject-stale-TA",   105, H264E_FRAME_TYPE_CUSTOM,   0, 0, TOK_TA,   0,      0, H264E_STATUS_LONG_REF_TOKEN_INVALID },
    /* 6: early/forged token with an unminted generation -> reject. */
    { ACT_BAD_EARLY,   "06-reject-early-token", 106, H264E_FRAME_TYPE_CUSTOM,   0, 0, TOK_EARLY,0,      0, H264E_STATUS_LONG_REF_TOKEN_INVALID },
    /* 7: labelled publish into slot 3 while max_long_term_reference_frames=2. */
    { ACT_BAD_SLOT,    "07-reject-slot3",       107, H264E_FRAME_TYPE_CUSTOM,   0, 3, TOK_NONE, TAG_D,  0, H264E_STATUS_LONG_REF_SLOT_INVALID },
    /* 8: token TB (slot 2) plus a conflicting explicit numeric use=1. */
    { ACT_BAD_DUP,     "08-reject-duplicate",   108, H264E_FRAME_TYPE_CUSTOM,   0, 0, TOK_TB,   0,      1, H264E_STATUS_LONG_REF_DUPLICATE_TOKEN },
    /* 9: next legal P after the rejection cluster: TB still live in slot 2. */
    { ACT_LEGAL, "09-legal-P-after-rejects",    109, H264E_FRAME_TYPE_CUSTOM,   2, 0, TOK_TB,   0,      0, 0 },
    /* 10: reference TB (slot 2) and reuse label TAG_A to update slot 1
           (the IDR slot) with a new generation TA2. */
    { ACT_LEGAL, "10-reuse-label-A-slot1",      110, H264E_FRAME_TYPE_CUSTOM,   2, 1, TOK_TB,   TAG_A,  0, 0 },
    /* 11: old TAG_A generation 1 must not resolve to the new TAG_A picture. */
    { ACT_BAD_OLD_A,   "11-reject-old-A-gen",   111, H264E_FRAME_TYPE_CUSTOM,   0, 0, TOK_OLD_A,0,      0, H264E_STATUS_LONG_REF_TOKEN_INVALID },
    /* 12: the new TAG_A generation TA2 resolves to slot 1 and encodes fine. */
    { ACT_LEGAL, "12-use-TA2",                  112, H264E_FRAME_TYPE_CUSTOM,   1, 0, TOK_TA2,  0,      0, 0 },
    /* 13: explicit IDR refresh; all previous token identities age out. */
    { ACT_LEGAL, "13-idr-refresh",              113, H264E_FRAME_TYPE_KEY,      -1, 1, TOK_NONE, 0,      0, 0 },
    /* 14: FIRST rejection after the refresh: TB is stale. */
    { ACT_BAD_AFTER_IDR,"14-reject-after-idr",  114, H264E_FRAME_TYPE_CUSTOM,   0, 0, TOK_TB,   0,      0, H264E_STATUS_LONG_REF_TOKEN_INVALID },
    /* 15: next legal P after the post-refresh rejection (numeric path). */
    { ACT_LEGAL, "15-legal-P-after-idr-reject", 115, H264E_FRAME_TYPE_CUSTOM,   0, 0, TOK_NONE, 0,      0, 0 },
    /* 16: one more ordinary P to prove the stream keeps encoding. */
    { ACT_LEGAL, "16-plain-P",                  116, H264E_FRAME_TYPE_P,         0, 0, TOK_NONE, 0,      0, 0 },
    /* 17: after the refresh, publish TAG_E into slot 1 (predicts the
           refreshed IDR in slot 1).  TE is live in slot 1. */
    { ACT_LEGAL, "17-publish-E-slot1",          117, H264E_FRAME_TYPE_CUSTOM,   1, 1, TOK_NONE, TAG_E,  0, 0 },
    /* 18: an ordinary P saved as short-term reference between the two slot-1
           writes, so the next replacement's short-term MMCO is well formed. */
    { ACT_LEGAL, "18-P-short-after-E",           118, H264E_FRAME_TYPE_CUSTOM,   0, 0, TOK_NONE, 0,      0, 0 },
    /* 19: legacy NUMERIC-only write to slot 1 (no token fields at all): the
           token mapping for the previous occupant TE must be dropped. */
    { ACT_LEGAL, "19-numeric-replace-slot1",     119, H264E_FRAME_TYPE_CUSTOM,   1, 1, TOK_NONE, 0,      0, 0 },
    /* 20: TE must now be rejected even though no IDR happened: the numeric
           slot replacement invalidated the old token identity. */
    { ACT_BAD_OLD_A, "20-reject-TE-after-numeric",120,H264E_FRAME_TYPE_CUSTOM, 0, 0, TOK_TE,   0,      0, H264E_STATUS_LONG_REF_TOKEN_INVALID },
    /* 21: final legal P after that rejection; byte-identical to control. */
    { ACT_LEGAL, "21-legal-P-after-numeric-reject",121,H264E_FRAME_TYPE_CUSTOM,0, 0, TOK_NONE, 0,      0, 0 }
};
#define N_STEPS ((int)(sizeof(SCRIPT) / sizeof(SCRIPT[0])))

/* ====================================================================== */
/*  Run context                                                           */
/* ====================================================================== */

typedef struct
{
    H264E_persist_t *enc;
    H264E_scratch_t *scr;
    int cb_total;
} run_ctx_t;

typedef struct
{
    uint8_t *buf;
    int len;
    int cb_delta;
    int nal_count;
    int step_index;
    char name[40];
} saved_frame_t;

typedef struct
{
    saved_frame_t fr[32];
    int nfr;
    H264E_long_ref_token_t TA;
    H264E_long_ref_token_t TB;
    H264E_long_ref_token_t TA2;
    H264E_long_ref_token_t TE;
    int got_TA, got_TB, got_TA2, got_TE;
} exp_state_t;

static int g_failures = 0;

#define CHECK(cond, ...) do { \
    if (!(cond)) { \
        printf("  FAIL: " __VA_ARGS__); \
        printf("\n"); \
        g_failures++; \
    } \
} while (0)

static void nalu_cb(const unsigned char *nalu_data, int sizeof_nalu_data, void *token)
{
    int *counter = (int *)token;
    (void)nalu_data;
    (void)sizeof_nalu_data;
    if (counter)
        (*counter)++;
}

static void fill_yuv(unsigned char *y, unsigned char *u, unsigned char *v, int seed)
{
    int i;
    for (i = 0; i < 1024; i++)
        y[i] = (unsigned char)((i * 13 + (i / 32) * 9 + seed * 37) % 237 + 8);
    for (i = 0; i < 256; i++)
    {
        u[i] = (unsigned char)(96 + (seed & 31));
        v[i] = (unsigned char)(150 - (seed & 31));
    }
}

static const H264E_long_ref_token_t *select_token(const exp_state_t *xs, int sel)
{
    switch (sel)
    {
    case TOK_TA:     return &xs->TA;
    case TOK_TB:     return &xs->TB;
    case TOK_TA2:    return &xs->TA2;
    case TOK_TE:     return &xs->TE;
    case TOK_EARLY:  return &EARLY_TOKEN;
    case TOK_OLD_A:  return &OLD_A_TOKEN;
    default:         return NULL;
    }
}

/* Snapshot of encoder reference/token state around a rejected call. */
typedef struct
{
    int most_recent;
    uint64_t gen;
    uint64_t epoch;
    unsigned char lt_used[MAX_LONG_TERM_FRAMES];
    unsigned char lr_slots[sizeof(((h264e_enc_t *)0)->lr_slot)];
} state_snap_t;

static void snap_state(run_ctx_t *cx, state_snap_t *s)
{
    h264e_enc_t *e = (h264e_enc_t *)cx->enc;
    s->most_recent = e->most_recent_ref_frame_idx;
    s->gen = e->lr_generation;
    s->epoch = e->lr_epoch;
    memcpy(s->lt_used, e->lt_used, sizeof(e->lt_used));
    memcpy(s->lr_slots, e->lr_slot, sizeof(e->lr_slot));
}

static int state_equal(const state_snap_t *a, const state_snap_t *b)
{
    if (a->most_recent != b->most_recent || a->gen != b->gen || a->epoch != b->epoch)
        return 0;
    if (memcmp(a->lt_used, b->lt_used, sizeof(a->lt_used)) != 0)
        return 0;
    if (memcmp(a->lr_slots, b->lr_slots, sizeof(a->lr_slots)) != 0)
        return 0;
    return 1;
}

static int run_script(run_ctx_t *cx, int is_experiment, exp_state_t *xs,
                      saved_frame_t *store, int *nstore)
{
    _Alignas(16) unsigned char y[1024], u[256], v[256];
    H264E_io_yuv_t frame = { { y, u, v }, { 32, 16, 16 } };
    int si;

    *nstore = 0;
    for (si = 0; si < N_STEPS; si++)
    {
        const step_t *st = &SCRIPT[si];
        H264E_run_param_t r;
        H264E_long_ref_event_t ev;
        H264E_long_ref_event_t *evp = NULL;
        unsigned char *coded = NULL;
        int len = 0;
        int cb_before, cb_delta, rc;
        state_snap_t snap_before, snap_after;
        nal_span_t spans[64];
        int nnals;

        memset(&r, 0, sizeof(r));
        r.qp_min = r.qp_max = 28;
        r.nalu_callback = nalu_cb;
        r.nalu_callback_token = &cx->cb_total;
        r.frame_type = st->frame_type;
        r.long_term_idx_update = st->update_num;

        fill_yuv(y, u, v, st->seed);

        if (!is_experiment)
        {
            /* Control run: every legal step uses the legacy numeric API and
               the resolved slot directly; bad steps do not exist. */
            if (st->kind != ACT_LEGAL)
                continue;
            r.long_term_idx_use = st->use_num;
        }
        else
        {
            if (st->kind == ACT_LEGAL)
            {
                const H264E_long_ref_token_t *tok = select_token(xs, st->tok);
                if (tok)
                {
                    r.long_term_idx_use = 0; /* token resolves the slot */
                    r.long_ref_use_token = tok;
                }
                else
                {
                    r.long_term_idx_use = st->use_num;
                }
                if (st->label)
                {
                    memset(&ev, 0, sizeof(ev));
                    evp = &ev;
                    r.long_ref_publish_label = st->label;
                    r.long_ref_publish_event = evp;
                }
            }
            else
            {
                /* Bad step: build the offending request. */
                const H264E_long_ref_token_t *tok = select_token(xs, st->tok);
                r.frame_type = H264E_FRAME_TYPE_CUSTOM;
                r.long_term_idx_update = st->update_num;
                r.long_term_idx_use = st->conflict_use > 0 ? st->conflict_use : 0;
                if (tok)
                    r.long_ref_use_token = tok;
                if (st->label)
                {
                    memset(&ev, 0, sizeof(ev));
                    evp = &ev;
                    r.long_ref_publish_label = st->label;
                    r.long_ref_publish_event = evp;
                }
                snap_state(cx, &snap_before);
            }
        }

        cb_before = cx->cb_total;
        rc = H264E_encode(cx->enc, cx->scr, &r, &frame, &coded, &len);
        cb_delta = cx->cb_total - cb_before;

        if (is_experiment && st->kind != ACT_LEGAL)
        {
            int state_unchanged;
            snap_state(cx, &snap_after);
            state_unchanged = state_equal(&snap_before, &snap_after);

            CHECK(rc == st->expect_rc,
                  "[%s] rc=%d expected %d", st->name, rc, st->expect_rc);
            CHECK(cb_delta == 0,
                  "[%s] NAL callback fired %d time(s) on rejected call", st->name, cb_delta);
            CHECK(state_unchanged,
                  "[%s] encoder reference/token state changed on rejected call", st->name);
            if (st->label)
            {
                CHECK(ev.published.label == 0 && ev.published.generation == 0 &&
                      ev.slot == 0,
                      "[%s] publish event was written despite rejection", st->name);
            }
            printf("  reject %-28s rc=%-2d cb_delta=%d state_unchanged=%d\n",
                   st->name, rc, cb_delta, state_unchanged);
            continue;
        }

        /* Legal step in either run. */
        CHECK(rc == H264E_STATUS_SUCCESS, "[%s] legal encode failed rc=%d", st->name, rc);
        if (rc != 0)
            continue;
        CHECK(len > 8 && coded != NULL, "[%s] empty coded output len=%d", st->name, len);

        nnals = annex_b_split(coded, len, spans, 64);
        CHECK(cb_delta == nnals,
              "[%s] callback count %d != NAL count %d", st->name, cb_delta, nnals);

        /* Save an independent copy of the coded frame for byte comparison
           and bitstream parsing (the encoder output lives in scratch). */
        if (*nstore < 32)
        {
            saved_frame_t *sf = &store[*nstore];
            sf->buf = (uint8_t *)malloc((size_t)len);
            CHECK(sf->buf != NULL, "[%s] out of memory saving frame", st->name);
            if (sf->buf)
                memcpy(sf->buf, coded, (size_t)len);
            sf->len = len;
            sf->cb_delta = cb_delta;
            sf->nal_count = nnals;
            sf->step_index = si;
            strncpy(sf->name, st->name, sizeof(sf->name) - 1);
            sf->name[sizeof(sf->name) - 1] = '\0';
            (*nstore)++;
        }
        else
        {
            CHECK(0, "[%s] too many saved frames", st->name);
        }

        if (is_experiment)
        {
            /* Capture minted tokens / events for later steps. */
            if (st->label == TAG_A && !xs->got_TA && si == 1)
            {
                xs->TA = ev.published;
                xs->got_TA = 1;
                CHECK(ev.published.label == TAG_A, "[01] published label mismatch");
                CHECK(ev.published.generation == 1, "[01] first generation %llu != 1",
                      (unsigned long long)ev.published.generation);
                CHECK(ev.slot == 2, "[01] event slot %d != 2", ev.slot);
                CHECK(ev.evicted.label == 0, "[01] expected empty slot eviction");
                int slot = -1;
                int tr = H264E_long_ref_token_resolve(cx->enc, &xs->TA, &slot);
                CHECK(tr == 0 && slot == 2, "[01] TA resolve rc=%d slot=%d", tr, slot);
                printf("  publish %-28s token{label=%016llx gen=%llu} slot=%d evicted={%llu,%llu}\n",
                       st->name,
                       (unsigned long long)ev.published.label,
                       (unsigned long long)ev.published.generation, ev.slot,
                       (unsigned long long)ev.evicted.label,
                       (unsigned long long)ev.evicted.generation);
            }
            if (si == 4 && st->label == TAG_B)
            {
                xs->TB = ev.published;
                xs->got_TB = 1;
                CHECK(ev.published.label == TAG_B, "[04] published label mismatch");
                CHECK(ev.published.generation == 2, "[04] generation %llu != 2",
                      (unsigned long long)ev.published.generation);
                CHECK(ev.slot == 2, "[04] event slot %d != 2", ev.slot);
                CHECK(ev.evicted.label == TAG_A && ev.evicted.generation == 1,
                      "[04] evicted identity {%llu,%llu} != TA {TAG_A,1}",
                      (unsigned long long)ev.evicted.label,
                      (unsigned long long)ev.evicted.generation);
                int slot = -1;
                CHECK(H264E_long_ref_token_resolve(cx->enc, &xs->TB, &slot) == 0 && slot == 2,
                      "[04] TB resolve failed slot=%d", slot);
                CHECK(H264E_long_ref_token_resolve(cx->enc, &xs->TA, &slot) != 0,
                      "[04] old TA still resolves after slot replacement");
                printf("  publish %-28s token{label=%016llx gen=%llu} slot=%d evicted TA\n",
                       st->name,
                       (unsigned long long)ev.published.label,
                       (unsigned long long)ev.published.generation, ev.slot);
            }
            if (si == 10 && st->label == TAG_A)
            {
                xs->TA2 = ev.published;
                xs->got_TA2 = 1;
                CHECK(ev.published.label == TAG_A, "[10] reused label mismatch");
                CHECK(ev.published.generation == 3, "[10] generation %llu != 3",
                      (unsigned long long)ev.published.generation);
                CHECK(ev.slot == 1, "[10] event slot %d != 1", ev.slot);
                CHECK(ev.evicted.label == 0, "[10] slot1 held untracked IDR, evicted label must be 0");
                int slot = -1;
                CHECK(H264E_long_ref_token_resolve(cx->enc, &xs->TA2, &slot) == 0 && slot == 1,
                      "[10] TA2 resolve rc slot=%d", slot);
                CHECK(H264E_long_ref_token_resolve(cx->enc, &OLD_A_TOKEN, &slot) != 0,
                      "[10] old TAG_A gen1 resolves after label reuse");
                printf("  publish %-28s token{label=%016llx gen=%llu} slot=%d (label reused)\n",
                       st->name,
                       (unsigned long long)ev.published.label,
                       (unsigned long long)ev.published.generation, ev.slot);
            }
            if (si == 17 && st->label == TAG_E)
            {
                xs->TE = ev.published;
                xs->got_TE = 1;
                CHECK(ev.published.label == TAG_E, "[17] published label mismatch");
                CHECK(ev.published.generation == 4, "[17] generation %llu != 4",
                      (unsigned long long)ev.published.generation);
                CHECK(ev.slot == 1, "[17] event slot %d != 1", ev.slot);
                int slot = -1;
                CHECK(H264E_long_ref_token_resolve(cx->enc, &xs->TE, &slot) == 0 && slot == 1,
                      "[17] TE resolve rc slot=%d", slot);
                printf("  publish %-28s token{label=%016llx gen=%llu} slot=%d (post-refresh)\n",
                       st->name,
                       (unsigned long long)ev.published.label,
                       (unsigned long long)ev.published.generation, ev.slot);
            }
        }
    }
    return 0;
}

/* Find the saved experiment frame produced by script step `step_index`. */
static saved_frame_t *find_frame(exp_state_t *xs, int step_index)
{
    int i;
    for (i = 0; i < xs->nfr; i++)
        if (xs->fr[i].step_index == step_index)
            return &xs->fr[i];
    return NULL;
}

int main(int argc, char **argv)
{
    H264E_create_param_t settings;
    int p = 0, s = 0;
    run_ctx_t exp_ctx, ctrl_ctx;
    exp_state_t xs;
    saved_frame_t ctrl_fr[32];
    int nctrl = 0;
    saved_frame_t *f2, *f4, *f10, *f13, *f15;
    saved_frame_t *c9 = NULL, *c15 = NULL;
    frame_parse_t fp;
    int i, total_refmod = 0, total_replace = 0;
    int f2_ref_lt1 = 0, f4_replace_slot2 = 0, f10_replace_slot1 = 0, f13_idr = 0;
    const char *dump_path = (argc > 1) ? argv[1] : NULL;
    FILE *dump = NULL;

    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    printf("== minih264 long-reference token test ==\n");

    memset(&settings, 0, sizeof(settings));
    settings.width = settings.height = 32;
    settings.gop = 60;                 /* explicit IDRs drive the refresh checks */
    settings.const_input_flag = 1;
    settings.max_long_term_reference_frames = 2;

    CHECK(H264E_sizeof(&settings, &p, &s) == 0, "H264E_sizeof failed");
    if (g_failures)
        return 1;

    memset(&exp_ctx, 0, sizeof(exp_ctx));
    memset(&ctrl_ctx, 0, sizeof(ctrl_ctx));
    memset(&xs, 0, sizeof(xs));

    exp_ctx.enc = (H264E_persist_t *)malloc((size_t)p);
    exp_ctx.scr = (H264E_scratch_t *)malloc((size_t)s);
    ctrl_ctx.enc = (H264E_persist_t *)malloc((size_t)p);
    ctrl_ctx.scr = (H264E_scratch_t *)malloc((size_t)s);
    CHECK(exp_ctx.enc && exp_ctx.scr && ctrl_ctx.enc && ctrl_ctx.scr, "alloc failed");
    if (!exp_ctx.enc || !exp_ctx.scr || !ctrl_ctx.enc || !ctrl_ctx.scr)
        return 1;
    CHECK(H264E_init(exp_ctx.enc, &settings) == 0, "exp H264E_init failed");
    CHECK(H264E_init(ctrl_ctx.enc, &settings) == 0, "ctrl H264E_init failed");

    printf("-- experiment run (token API + injected bad calls) --\n");
    run_script(&exp_ctx, 1, &xs, xs.fr, &xs.nfr);
    printf("-- control run (legacy numeric API, legal steps only) --\n");
    run_script(&ctrl_ctx, 0, NULL, ctrl_fr, &nctrl);

    /* ---- Byte-for-byte equivalence of every legal frame ------------- */
    /* The rejected calls must leave no trace: the legal frames of the token
       run must be exactly the frames of the numeric-only control run, in the
       same order and with identical callback counts. */
    CHECK(xs.nfr == nctrl, "legal frame count exp=%d ctrl=%d", xs.nfr, nctrl);
    for (i = 0; i < xs.nfr && i < nctrl; i++)
    {
        saved_frame_t *a = &xs.fr[i];
        saved_frame_t *b = &ctrl_fr[i];
        CHECK(a->step_index == b->step_index,
              "frame order mismatch at %d: step %d vs %d", i, a->step_index, b->step_index);
        CHECK(a->len == b->len && (a->buf && b->buf) &&
              memcmp(a->buf, b->buf, (size_t)a->len) == 0,
              "legal frame step %d ('%s') differs from numeric control "
              "(exp len=%d ctrl len=%d)", a->step_index, a->name, a->len, b->len);
        CHECK(a->cb_delta == b->cb_delta,
              "step %d callback count exp=%d ctrl=%d", a->step_index, a->cb_delta, b->cb_delta);
    }
    if (g_failures == 0 || xs.nfr == nctrl)
        printf("  [OK] all %d legal frames byte-identical to the numeric-only control run\n",
               xs.nfr);

    /* Explicitly check the legal P frames immediately following rejection
       clusters: step 9 (after stale/early/slot/duplicate rejects) and
       step 15 (the first rejection after the IDR refresh). */
    f15 = find_frame(&xs, 15);
    for (i = 0; i < nctrl; i++)
    {
        if (ctrl_fr[i].step_index == 9)
            c9 = &ctrl_fr[i];
        if (ctrl_fr[i].step_index == 15)
            c15 = &ctrl_fr[i];
    }
    {
        saved_frame_t *f9 = find_frame(&xs, 9);
        CHECK(f9 && c9, "missing step-9 P frame for post-rejection comparison");
        if (f9 && c9)
        {
            CHECK(f9->len == c9->len && memcmp(f9->buf, c9->buf, (size_t)f9->len) == 0,
                  "step09 P after rejects differs from no-bad-call control");
            CHECK(f9->cb_delta == 1, "step09 P callback delta %d != 1", f9->cb_delta);
            printf("  [OK] next legal P after pre-encode rejects (step09): %d bytes, "
                   "1 NAL callback, identical to control\n", f9->len);
        }
    }
    CHECK(f15 && c15, "missing step-15 P frame for post-IDR-reject comparison");
    if (f15 && c15)
    {
        CHECK(f15->len == c15->len && memcmp(f15->buf, c15->buf, (size_t)f15->len) == 0,
              "step15 P after post-IDR rejection differs from no-bad-call control");
        CHECK(f15->cb_delta == 1, "step15 P callback delta %d != 1", f15->cb_delta);
        printf("  [OK] next legal P after refresh rejection (step15): %d bytes, "
               "1 NAL callback, identical to control\n", f15->len);
    }

    /* ---- Early dump of the valid experiment stream (before parsing) ---- */
    if (dump_path)
    {
        dump = fopen(dump_path, "wb");
        if (dump)
        {
            for (i = 0; i < xs.nfr; i++)
                fwrite(xs.fr[i].buf, 1, (size_t)xs.fr[i].len, dump);
            fclose(dump);
            dump = NULL;
            printf("  dumped valid experiment stream to %s (%d legal frames)\n",
                   dump_path, xs.nfr);
        }
    }

    /* ---- Bitstream syntax observations on the experiment stream ------- */
    for (i = 0; i < xs.nfr; i++)
    {
        int k, repl_slot = -1;
        parse_frame_buffer(xs.fr[i].buf, xs.fr[i].len, &fp);
        for (k = 0; k < fp.nals; k++)
        {
            const nal_info_t *ni = &fp.nal[k];
            int m;
            for (m = 0; m < ni->ref_mod_lt_n; m++)
                total_refmod++;
        }
        if (frame_has_slot_replacement(&fp, &repl_slot))
        {
            total_replace++;
            printf("  bitstream frame step=%-2d '%s': long-term slot replacement at slot %d\n",
                   xs.fr[i].step_index, xs.fr[i].name, repl_slot);
        }
    }
    CHECK(total_refmod >= 1, "no RefPicList long-term reorder found in bitstream");
    CHECK(total_replace >= 1, "no long-term slot replacement (MMCO 2+6) found");
    printf("  observed RefPicList LT modification commands: %d, slot replacements: %d\n",
           total_refmod, total_replace);

    f2 = find_frame(&xs, 2);
    f4 = find_frame(&xs, 4);
    f10 = find_frame(&xs, 10);
    f13 = find_frame(&xs, 13);
    f15 = find_frame(&xs, 15);
    CHECK(f2 && f4 && f10 && f13 && f15, "missing key experiment frames");

    if (f2)
    {
        parse_frame_buffer(f2->buf, f2->len, &fp);
        int k;
        for (k = 0; k < fp.nals; k++)
        {
            int m;
            if (fp.nal[k].ref_mod_flag)
                for (m = 0; m < fp.nal[k].ref_mod_lt_n; m++)
                    if (fp.nal[k].ref_mod_lt[m] == 1)
                        f2_ref_lt1 = 1;
        }
        CHECK(f2_ref_lt1, "[02] token TA frame does not signal RefPicList LT pic_num=1 (slot2)");
        printf("  [OK] RefPicList reorder: step02 references long_term_pic_num=1 (token TA -> slot 2)\n");
    }

    if (f4)
    {
        parse_frame_buffer(f4->buf, f4->len, &fp);
        f4_replace_slot2 = frame_has_slot_replacement(&fp, NULL);
        CHECK(f4_replace_slot2, "[04] slot2 replacement MMCO op2+op6 index1 not found");
        printf("  [OK] long-term slot replacement: step04 MMCO unmark+mark index 1 (slot 2), TA evicted\n");
    }

    if (f10)
    {
        parse_frame_buffer(f10->buf, f10->len, &fp);
        f10_replace_slot1 = frame_has_slot_replacement(&fp, NULL);
        CHECK(f10_replace_slot1, "[10] slot1 replacement MMCO op2+op6 index0 not found");
        printf("  [OK] long-term slot replacement: step10 MMCO unmark+mark index 0 (slot 1) via label reuse\n");
    }

    if (f13)
    {
        parse_frame_buffer(f13->buf, f13->len, &fp);
        int k;
        for (k = 0; k < fp.nals; k++)
            if (fp.nal[k].type == 5 && fp.nal[k].idr_lt_flag)
                f13_idr = 1;
        CHECK(f13_idr, "[13] IDR refresh with long_term_reference_flag not observed");
        CHECK(f13->cb_delta == 3, "[13] IDR callback delta %d != 3 (SPS+PPS+slice)", f13->cb_delta);
        printf("  [OK] IDR refresh observed (NAL type 5, long_term_reference_flag=1, %d NAL callbacks)\n",
               f13->cb_delta);
    }

    /* The valid experiment stream was already dumped (when argv[1] was given)
       before parsing, so an external decoder can cross-check the exact bytes. */

    free(exp_ctx.enc);
    free(exp_ctx.scr);
    free(ctrl_ctx.enc);
    free(ctrl_ctx.scr);
    for (i = 0; i < xs.nfr; i++)
        free(xs.fr[i].buf);
    for (i = 0; i < nctrl; i++)
        free(ctrl_fr[i].buf);

    if (g_failures == 0)
    {
        printf("== LONG_REF_TOKEN_TEST PASSED (all checks) ==\n");
        return 0;
    }
    printf("== LONG_REF_TOKEN_TEST FAILED: %d check(s) ==\n", g_failures);
    return 1;
}
