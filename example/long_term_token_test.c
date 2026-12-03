/*
    Long-term reference token interface test.

    Uses generated YUV frames (no video material) and parses the real H.264
    bitstream produced by the encoder. It checks:
      - RefPicList reordering (long_term_pic_num) actually appears in a P slice
      - a long-term slot replacement (MMCO 2 + MMCO 6) actually appears
      - an IDR refresh invalidates older tokens, so the first reference after
        the refresh is rejected
      - rejection happens before encoding: no NALU callback is invoked and the
        next legal frame is bit-identical to a run without the bad call
      - the numeric long_term_idx interface keeps working and invalidates the
        token of a slot it overwrites
*/
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MINIH264_IMPLEMENTATION
#include "../minih264e.h"

#define W 32
#define H 32

typedef struct
{
    int nalu_calls;
} cb_state_t;

static void nalu_cb(const unsigned char *data, int size, void *token)
{
    (void)data;
    (void)size;
    ((cb_state_t*)token)->nalu_calls++;
}

/* ------------------------------------------------------------------ */
/* Bitstream parsing helpers                                           */
/* ------------------------------------------------------------------ */

typedef struct
{
    const uint8_t *p;
    int pos;    // bit position
    int nbits;
} br_t;

static int br_bit(br_t *b)
{
    int bit = (b->p[b->pos >> 3] >> (7 - (b->pos & 7))) & 1;
    b->pos++;
    return bit;
}

static uint32_t br_u(br_t *b, int n)
{
    uint32_t v = 0;
    while (n--)
    {
        v = (v << 1) | (uint32_t)br_bit(b);
    }
    return v;
}

static uint32_t br_ue(br_t *b)
{
    int zeros = 0;
    uint32_t v;
    while (!br_bit(b))
    {
        zeros++;
        assert(zeros < 32);
    }
    v = br_u(b, zeros);
    return ((uint32_t)1 << zeros) - 1 + v;
}

/* Remove emulation prevention bytes, return RBSP size */
static int rbsp_unpack(const uint8_t *src, int size, uint8_t *dst)
{
    int i, j = 0, zeros = 0;
    for (i = 0; i < size; i++)
    {
        if (zeros >= 2 && src[i] == 3)
        {
            zeros = 0;  // skip emulation prevention byte
            continue;
        }
        zeros = src[i] ? 0 : zeros + 1;
        dst[j++] = src[i];
    }
    return j;
}

typedef struct
{
    int saw_ref_list_reorder;   // long_term_pic_num in ref_pic_list_modification
    int saw_lt_replace;         // MMCO 2 (unmark long-term) followed by MMCO 6
    int lt_pic_nums;            // number of RefPicList reorder entries
} stream_facts_t;

/*
    Parse the slice header of a P/IDR slice far enough to observe the
    reference list modification and dec_ref_pic_marking syntax.
*/
static void parse_slice(const uint8_t *nal, int size, stream_facts_t *facts)
{
    uint8_t buf[4096];
    br_t b;
    int rbsp_size;
    int slice_type, type = nal[0] & 0x1f;
    int mmco_seen_6 = 0, mmco_seen_2 = 0;
    int nmb;

    if (type != 1 && type != 5)
    {
        return;
    }
    rbsp_size = rbsp_unpack(nal + 1, size - 1, buf);
    b.p = buf;
    b.pos = 0;
    b.nbits = rbsp_size * 8;

    br_ue(&b);                          // first_mb_in_slice
    slice_type = (int)br_ue(&b);        // slice_type
    if (slice_type >= 5)
    {
        slice_type -= 5;
    }
    br_ue(&b);                          // pic_parameter_set_id
    br_u(&b, 5);                        // frame_num (log2_max_frame_num_minus4=1)
    if (type == 5)
    {
        br_ue(&b);                      // idr_pic_id
    }
    if (slice_type == 0)                // P slice
    {
        int override, mod_flag;
        override = br_bit(&b);          // num_ref_idx_active_override_flag
        if (override)
        {
            br_ue(&b);
            br_ue(&b);
        }
        mod_flag = br_bit(&b);          // ref_pic_list_modification_flag_l0
        if (mod_flag)
        {
            for (;;)
            {
                int idc = (int)br_ue(&b);
                if (idc == 2)           // long_term_pic_num
                {
                    br_ue(&b);
                    facts->lt_pic_nums++;
                    facts->saw_ref_list_reorder = 1;
                } else if (idc == 0 || idc == 1)
                {
                    br_ue(&b);
                } else
                {
                    assert(idc == 3);   // end of loop
                    break;
                }
            }
        }
    }
    // dec_ref_pic_marking()
    if (type == 5)
    {
        br_u(&b, 2);                    // no_output_of_prior_pics | long_term_reference_flag
    } else
    {
        int adaptive = br_bit(&b);
        if (adaptive)
        {
            for (;;)
            {
                int op = (int)br_ue(&b);
                if (op == 0)
                {
                    break;
                }
                switch (op)
                {
                case 1: br_ue(&b); break;               // unmark short-term
                case 2: br_ue(&b); mmco_seen_2 = 1; break; // unmark long-term
                case 3: br_ue(&b); br_ue(&b); break;    // short-term -> long-term
                case 4: br_ue(&b); break;               // max long-term frame idx
                case 6: br_ue(&b); mmco_seen_6 = 1; break; // mark current long-term
                default: assert(0);
                }
            }
        }
    }
    if (mmco_seen_2 && mmco_seen_6)
    {
        facts->saw_lt_replace = 1;
    }
    (void)nmb;
}

static void scan_stream(const unsigned char *data, int length, stream_facts_t *facts)
{
    const uint8_t *p = data;
    int i;
    for (i = 0; i + 3 < length; i++)
    {
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1)
        {
            int start = i + 3;
            int end = start;
            while (end < length)
            {
                if (end + 2 < length && data[end] == 0 && data[end + 1] == 0 && data[end + 2] == 1)
                {
                    break;
                }
                if (end + 3 < length && data[end] == 0 && data[end + 1] == 0 &&
                    data[end + 2] == 0 && data[end + 3] == 1)
                {
                    break;
                }
                end++;
            }
            parse_slice(data + start, end - start, facts);
            i = end - 1;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Encoder harness                                                     */
/* ------------------------------------------------------------------ */

typedef struct
{
    H264E_persist_t *enc;
    H264E_scratch_t *scratch;
    H264E_create_param_t par;
    cb_state_t cb;
    _Alignas(16) unsigned char y[W*H], u[(W/2)*(H/2)], v[(W/2)*(H/2)];
} harness_t;

static void fill_yuv(harness_t *h, int frame_no)
{
    int i;
    for (i = 0; i < W*H; i++)
    {
        h->y[i] = (unsigned char)((i * 7 + frame_no * 29 + i / W * 13) % 220 + 16);
    }
    for (i = 0; i < (W/2)*(H/2); i++)
    {
        h->u[i] = (unsigned char)(96 + (frame_no * 9) % 31);
        h->v[i] = (unsigned char)(140 + (frame_no * 5) % 31);
    }
}

static void harness_init(harness_t *h)
{
    int p, s;
    memset(h, 0, sizeof(*h));
    h->par.width = W;
    h->par.height = H;
    h->par.gop = 0;
    h->par.const_input_flag = 1;
    h->par.max_long_term_reference_frames = 2;
    assert(H264E_sizeof(&h->par, &p, &s) == 0);
    h->enc = (H264E_persist_t*)malloc(p);
    h->scratch = (H264E_scratch_t*)malloc(s);
    assert(h->enc && h->scratch && H264E_init(h->enc, &h->par) == 0);
}

static void harness_free(harness_t *h)
{
    free(h->scratch);
    free(h->enc);
}

/*
    Encode one frame. Returns the encoder status. On success the coded bytes
    are copied into out (malloc'd) and out_size is set.
*/
static int encode_frame(harness_t *h, H264E_run_param_t *run, int frame_no,
    unsigned char **out, int *out_size)
{
    H264E_io_yuv_t f;
    unsigned char *coded = NULL;
    int size = 0, ret;

    fill_yuv(h, frame_no);
    f.yuv[0] = h->y;
    f.yuv[1] = h->u;
    f.yuv[2] = h->v;
    f.stride[0] = W;
    f.stride[1] = f.stride[2] = W/2;
    run->nalu_callback = nalu_cb;
    run->nalu_callback_token = &h->cb;
    ret = H264E_encode(h->enc, h->scratch, run, &f, &coded, &size);
    if (out)
    {
        *out = NULL;
        *out_size = 0;
        if (ret == H264E_STATUS_SUCCESS)
        {
            *out = (unsigned char*)malloc(size);
            assert(*out);
            memcpy(*out, coded, size);
            *out_size = size;
        }
    }
    return ret;
}

static H264E_run_param_t base_run(void)
{
    H264E_run_param_t r;
    memset(&r, 0, sizeof(r));
    r.qp_min = r.qp_max = 28;
    return r;
}

int main(void)
{
    harness_t h, clean;
    H264E_run_param_t run;
    H264E_long_term_info_t info;
    H264E_long_term_token_t tok_a, tok_b, tok_c, tok_new;
    unsigned char *buf = NULL, *buf2 = NULL;
    int size = 0, size2 = 0;
    stream_facts_t facts;

    memset(&facts, 0, sizeof(facts));
    harness_init(&h);
    harness_init(&clean);

    /* ---- frame 0: IDR (DEFAULT frame type, first frame) ---- */
    run = base_run();
    assert(encode_frame(&h, &run, 0, &buf, &size) == H264E_STATUS_SUCCESS);
    scan_stream(buf, size, &facts);
    free(buf);

    /* ---- frame 1: publish token A into slot 1, no explicit reference ---- */
    memset(&info, 0, sizeof(info));
    info.label = 0x0123456789ABCDEFull;  /* label wider than 32 bits */
    info.update_slot = 1;
    info.ref_valid = 0;
    run = base_run();
    run.frame_type = H264E_FRAME_TYPE_CUSTOM;
    run.long_term_info = &info;
    assert(encode_frame(&h, &run, 1, &buf, &size) == H264E_STATUS_SUCCESS);
    assert(info.new_token.label == 0x0123456789ABCDEFull);
    assert(info.new_token.generation != 0);
    assert(info.new_token.slot == 1);
    assert(info.evicted_token.slot == 0);      // slot 1 had no token yet
    tok_a = info.new_token;
    scan_stream(buf, size, &facts);
    free(buf);

    /* ---- frame 2: reference token A (slot 1) and publish B in slot 2 ---- */
    memset(&info, 0, sizeof(info));
    info.label = 0xB2;
    info.update_slot = 2;
    info.ref_valid = 1;
    info.ref = tok_a;
    run = base_run();
    run.frame_type = H264E_FRAME_TYPE_CUSTOM;
    run.long_term_info = &info;
    assert(encode_frame(&h, &run, 2, &buf, &size) == H264E_STATUS_SUCCESS);
    assert(info.new_token.label == 0xB2 && info.new_token.slot == 2);
    assert(info.new_token.generation != tok_a.generation);
    tok_b = info.new_token;
    scan_stream(buf, size, &facts);
    free(buf);

    /* ---- frame 3: reference B (slot 2), publish C into slot 1 (evict A) ---- */
    memset(&info, 0, sizeof(info));
    info.label = 0xC3;
    info.update_slot = 1;
    info.ref_valid = 1;
    info.ref = tok_b;
    run = base_run();
    run.frame_type = H264E_FRAME_TYPE_CUSTOM;
    run.long_term_info = &info;
    assert(encode_frame(&h, &run, 3, &buf, &size) == H264E_STATUS_SUCCESS);
    assert(info.new_token.label == 0xC3 && info.new_token.slot == 1);
    assert(info.evicted_token.label == tok_a.label);
    assert(info.evicted_token.generation == tok_a.generation);
    assert(info.evicted_token.slot == tok_a.slot);
    tok_c = info.new_token;
    scan_stream(buf, size, &facts);
    free(buf);

    /* Real-bitstream checks: RefPicList reorder and a slot replacement */
    assert(facts.saw_ref_list_reorder);
    assert(facts.saw_lt_replace);
    printf("bitstream: ref_list_reorders=%d slot_replacements=seen\n", facts.lt_pic_nums);

    /* Twin clean encoder gets exactly the same history so far. */
    memset(&facts, 0, sizeof(facts));
    {
        unsigned char *b1;
        int s1;
        run = base_run();
        assert(encode_frame(&clean, &run, 0, &b1, &s1) == H264E_STATUS_SUCCESS); free(b1);
        memset(&info, 0, sizeof(info));
        info.label = 0x0123456789ABCDEFull; info.update_slot = 1; info.ref_valid = 0;
        run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
        assert(encode_frame(&clean, &run, 1, &b1, &s1) == H264E_STATUS_SUCCESS);
        tok_a = info.new_token; free(b1);
        memset(&info, 0, sizeof(info));
        info.label = 0xB2; info.update_slot = 2; info.ref_valid = 1; info.ref = tok_a;
        run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
        assert(encode_frame(&clean, &run, 2, &b1, &s1) == H264E_STATUS_SUCCESS);
        tok_b = info.new_token; free(b1);
        memset(&info, 0, sizeof(info));
        info.label = 0xC3; info.update_slot = 1; info.ref_valid = 1; info.ref = tok_b;
        run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
        assert(encode_frame(&clean, &run, 3, &b1, &s1) == H264E_STATUS_SUCCESS);
        tok_c = info.new_token; free(b1);
    }

    /*
        Bad submissions on the main encoder. Each one must be rejected before
        any NALU callback and before any reference state change.
    */
    {
        int cb_before;

        /* stale token: A was evicted by C */
        memset(&info, 0, sizeof(info));
        info.ref_valid = 1;
        info.ref = tok_a;
        run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
        cb_before = h.cb.nalu_calls;
        assert(encode_frame(&h, &run, 4, NULL, NULL) == H264E_STATUS_BAD_LONG_TERM_TOKEN);
        assert(h.cb.nalu_calls == cb_before);
        printf("rejected stale token\n");

        /* early token: never published generation */
        memset(&info, 0, sizeof(info));
        info.ref_valid = 1;
        info.ref.label = 0x1234; info.ref.generation = 0xFFFFFFFFu; info.ref.slot = 1;
        run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
        cb_before = h.cb.nalu_calls;
        assert(encode_frame(&h, &run, 4, NULL, NULL) == H264E_STATUS_BAD_LONG_TERM_TOKEN);
        assert(h.cb.nalu_calls == cb_before);

        /* duplicate active label: B is active in slot 2, ask for slot 1 */
        memset(&info, 0, sizeof(info));
        info.label = 0xB2; info.update_slot = 1;
        run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
        cb_before = h.cb.nalu_calls;
        assert(encode_frame(&h, &run, 4, NULL, NULL) == H264E_STATUS_BAD_LONG_TERM_TOKEN);
        assert(h.cb.nalu_calls == cb_before);

        /* unusable slot */
        memset(&info, 0, sizeof(info));
        info.label = 0xD4; info.update_slot = 3;
        run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
        cb_before = h.cb.nalu_calls;
        assert(encode_frame(&h, &run, 4, NULL, NULL) == H264E_STATUS_BAD_LONG_TERM_SLOT);
        assert(h.cb.nalu_calls == cb_before);
        printf("rejected early token, duplicate label and bad slot (no NALU callbacks)\n");
    }

    /* Next legal frame must match the clean encoder bit-for-bit. */
    memset(&info, 0, sizeof(info));
    info.label = 0xD4; info.update_slot = 2; info.ref_valid = 1; info.ref = tok_c;
    run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
    assert(encode_frame(&h, &run, 4, &buf, &size) == H264E_STATUS_SUCCESS);
    tok_new = info.new_token;
    assert(encode_frame(&clean, &run, 4, &buf2, &size2) == H264E_STATUS_SUCCESS);
    assert(size == size2 && memcmp(buf, buf2, size) == 0);
    free(buf); free(buf2);
    printf("post-reject frame identical to clean run (%d bytes)\n", size);

    /* ---- IDR refresh invalidates every old token ---- */
    memset(&info, 0, sizeof(info));
    run = base_run();
    run.frame_type = H264E_FRAME_TYPE_KEY;
    assert(encode_frame(&h, &run, 5, &buf, &size) == H264E_STATUS_SUCCESS);
    free(buf);

    /* first reference after the refresh must be rejected */
    memset(&info, 0, sizeof(info));
    info.ref_valid = 1;
    info.ref = tok_new;
    run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
    {
        int cb_before = h.cb.nalu_calls;
        assert(encode_frame(&h, &run, 6, NULL, NULL) == H264E_STATUS_BAD_LONG_TERM_TOKEN);
        assert(h.cb.nalu_calls == cb_before);
    }
    printf("first reference after IDR refresh rejected\n");

    /* ---- recovering frame, then re-using the same label invalidates the
            old token even though the label matches ---- */
    memset(&info, 0, sizeof(info));
    info.label = 0xE5; info.update_slot = 1;
    run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
    assert(encode_frame(&h, &run, 6, NULL, NULL) == H264E_STATUS_SUCCESS);
    tok_a = info.new_token;

    memset(&info, 0, sizeof(info));
    info.label = 0xE5; info.update_slot = 1;    /* same label, same slot */
    run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
    assert(encode_frame(&h, &run, 7, NULL, NULL) == H264E_STATUS_SUCCESS);
    assert(info.new_token.generation != tok_a.generation);
    assert(info.evicted_token.generation == tok_a.generation);
    tok_b = info.new_token;

    memset(&info, 0, sizeof(info));
    info.ref_valid = 1;
    info.ref = tok_a;                           /* old generation of same label */
    run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
    assert(encode_frame(&h, &run, 8, NULL, NULL) == H264E_STATUS_BAD_LONG_TERM_TOKEN);
    printf("re-used label does not revive the old token\n");

    /* ---- reference an existing token without updating any long-term slot:
            the frame only becomes the short-term reference ---- */
    memset(&info, 0, sizeof(info));
    info.label = 0xBEEF;        // no slot update => no token is published
    info.update_slot = 0;
    info.ref_valid = 1;
    info.ref = tok_b;
    run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
    assert(encode_frame(&h, &run, 8, NULL, NULL) == H264E_STATUS_SUCCESS);
    assert(info.new_token.slot == 0 && info.evicted_token.slot == 0);
    assert(info.new_token.generation == 0);
    printf("reference-only submission publishes no token\n");

    /* ---- numeric API keeps working and invalidates the token it overwrites ---- */
    memset(&info, 0, sizeof(info));
    info.label = 0xF6; info.update_slot = 1;    /* active token in slot 1 */
    run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
    assert(encode_frame(&h, &run, 8, NULL, NULL) == H264E_STATUS_SUCCESS);
    tok_c = info.new_token;

    run = base_run();
    run.frame_type = H264E_FRAME_TYPE_CUSTOM;
    run.long_term_idx_use = 0;                  /* short-term / most recent */
    run.long_term_idx_update = 1;               /* numeric overwrite of slot 1 */
    assert(encode_frame(&h, &run, 9, NULL, NULL) == H264E_STATUS_SUCCESS);

    memset(&info, 0, sizeof(info));
    info.ref_valid = 1;
    info.ref = tok_c;                           /* token of numerically overwritten slot */
    run = base_run(); run.frame_type = H264E_FRAME_TYPE_CUSTOM; run.long_term_info = &info;
    assert(encode_frame(&h, &run, 10, NULL, NULL) == H264E_STATUS_BAD_LONG_TERM_TOKEN);
    printf("numeric slot update invalidates the old token; numeric API still works\n");

    harness_free(&h);
    harness_free(&clean);
    puts("long-term token tests passed");
    return 0;
}
