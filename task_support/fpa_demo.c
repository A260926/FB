/*
 * fpa_demo.c - Frame Packing Arrangement (H.264 D.1.26) demo and self-test
 *
 * This program is both the executable specification and the regression
 * suite for the fpa_sei / fpa_resolver modules.  It has four parts:
 *
 *   1. Locked, hand-computed byte vectors for three independent FPA
 *      payloads -- a side-by-side message WITH sampling grid
 *      (Arrangement ID 0, type 3, repetition_period 1), a top-bottom
 *      message WITHOUT grid fields (ID 1, type 4, quincunx=1,
 *      repetition_period 0) and an ID-1 cancellation -- plus two
 *      payloads captured from x264's --frame-packing writer as an
 *      independent encoder cross-check.  Every vector is encoded from
 *      the typed struct, decoded back and re-encoded byte-identically.
 *
 *   2. h264bitstream integration: an SEI NAL that carries the original
 *      raw unknown message (payloadType 200, payload
 *      13 00 00 02 which exercises emulation-prevention escaping) next
 *      to the typed FPA message is written with write_nal_unit() and
 *      compared byte-for-byte against a hand-built expected NAL.  The
 *      NAL is then read back with read_nal_unit(), the FPA is decoded
 *      through the typed API and rewritten from the typed struct; the
 *      unknown neighbor and its legacy sei_t::data access stay intact.
 *
 *   3. A hand-computable I/P/B reorder scenario with two Arrangement IDs.
 *      Decode/NAL feed order is  I0, P4, B1, B2, P5, B3, B6, I7
 *      while the display consumes POC 0..7 in presentation order
 *      I0 B1 B2 B3 P4 P5 B6 I7.  Expected per-ID and display conclusions
 *      are asserted row by row for three independent runs:
 *        (a) resolver fed in decode order from typed structs;
 *        (b) resolver fed in presentation order;
 *        (c) the whole chain through h264bitstream write/read.
 *
 *   4. Invariants: frozen delivered conclusions under late feeds,
 *      explicit rejection of repetition_period values other than 0/1
 *      (with selective staging), period-0 expiry that never restores an
 *      earlier persistent same-ID message, per-ID cancel isolation, and
 *      clearing of the previous sequence on a cvs_id switch.
 *
 * Build/run:  task_support/fpa_check.sh
 * Exit status 0 and the final "FPA_DEMO_OK" line mean all checks passed.
 *
 * This file is part of the h264bitstream task work and is released under
 * the same LGPL terms as the library.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "h264_stream.h"
#include "h264_sei.h"
#include "fpa_sei.h"
#include "fpa_resolver.h"

static int g_failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("  CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_failures++; \
    } \
} while (0)

#define CHECK_RC(rc, want) do { \
    int _rc_ = (rc); int _want_ = (want); \
    if (_rc_ != _want_) { \
        printf("  CHECK FAILED %s:%d: rc=%d expected %d (%s)\n", \
               __FILE__, __LINE__, _rc_, _want_, #rc); \
        g_failures++; \
    } \
} while (0)

static int mem_find(const uint8_t* hay, int hay_len,
                    const uint8_t* needle, int needle_len)
{
    int i, j;
    if (needle_len <= 0 || hay_len < needle_len) return 0;
    for (i = 0; i + needle_len <= hay_len; i++)
    {
        for (j = 0; j < needle_len; j++)
        {
            if (hay[i + j] != needle[j]) break;
        }
        if (j == needle_len) return 1;
    }
    return 0;
}

static void print_vector_line(const char* name, const uint8_t* p, size_t n)
{
    size_t i;
    printf("VECTOR %-8s", name);
    for (i = 0; i < n; i++) printf(" %02X", p[i]);
    printf("\n");
}

static const char* layout_name(fpa_layout_class_t l)
{
    switch (l)
    {
        case FPA_LAYOUT_SBS:  return "SBS";
        case FPA_LAYOUT_TAB:  return "TAB";
        case FPA_LAYOUT_CHECKERBOARD: return "checkerboard";
        case FPA_LAYOUT_COLUMN_INTERLEAVE: return "col-interleave";
        case FPA_LAYOUT_ROW_INTERLEAVE: return "row-interleave";
        case FPA_LAYOUT_FRAME_ALTERNATION: return "frame-alt";
        case FPA_LAYOUT_OTHER: return "other";
        default: return "none";
    }
}

static const char* interp_name(int v)
{
    if (v == 1) return "frame0=L";
    if (v == 0) return "frame0=R";
    return "interp=?";
}

/* Build a typed message with the field choices used by the hand vectors. */
static fpa_message_t make_fpa(uint32_t id, int cancel, uint8_t type,
                              int quincunx, uint8_t interp, int grid_present,
                              uint8_t gx0, uint8_t gy0, uint8_t gx1, uint8_t gy1,
                              uint32_t period)
{
    fpa_message_t m;
    memset(&m, 0, sizeof(m));
    m.arrangement_id = id;
    m.cancel_flag = cancel;
    m.arrangement_type = type;
    m.quincunx_sampling_flag = quincunx;
    m.content_interpretation_type = interp;
    m.spatial_flipping_flag = 0;
    m.frame0_flipped_flag = 0;
    m.field_views_flag = 0;
    /* Body flags exist only in the non-cancel syntax. */
    m.current_frame_is_frame0_flag = cancel ? 0 : 1;
    m.frame0_self_contained_flag = cancel ? 0 : 1;
    m.frame1_self_contained_flag = cancel ? 0 : 1;
    m.grid_present = grid_present;
    m.frame0_grid_position_x = gx0;
    m.frame0_grid_position_y = gy0;
    m.frame1_grid_position_x = gx1;
    m.frame1_grid_position_y = gy1;
    m.reserved_byte = 0x00;
    m.repetition_period = period;
    m.extension_flag = 0;
    return m;
}

/* ---- locked independent byte vectors (hand computed, see README) ---- */

static const uint8_t V_G[] =
    { 0x81, 0x81, 0x1C, 0x00, 0x40, 0x01, 0x20 };              /* ID0 SBS grid p1 */
static const uint8_t V_N[] =
    { 0x40, 0x90, 0x87, 0x00, 0xA0 };                          /* ID1 TAB no-grid p0 */
static const uint8_t V_C[] =
    { 0x54 };                                                  /* ID1 cancel */
static const uint8_t V_E3[] =
    { 0x40, 0x80, 0x87, 0x00, 0x10, 0x00, 0x48 };             /* ID1 TAB grid p1 */
static const uint8_t V_E4[] =
    { 0x40, 0x60, 0x47, 0x00, 0x10, 0x00, 0xA0 };             /* ID1 SBS grid p0 */
static const uint8_t V_BAD[] =
    { 0x60, 0x60, 0x47, 0x00, 0x10, 0x00, 0x68 };             /* ID2 SBS period=2 */

/* Independent encoder reference: x264 --frame-packing 3 / 4 (id 0,
 * interp 1, all grid positions zero, period 1). */
static const uint8_t V_X264_SBS[] =
    { 0x81, 0x81, 0x00, 0x00, 0x00, 0x01, 0x20 };
static const uint8_t V_X264_TAB[] =
    { 0x82, 0x01, 0x00, 0x00, 0x00, 0x01, 0x20 };

/* Hand-built complete SEI NAL (NAL unit bytes, no Annex-B start code):
 *   06                 NAL header (type 6 SEI, nal_ref_idc=0)
 *   C8 04              unknown SEI msg type 200 size 4
 *   13 00 00 03 02     raw payload 13 00 00 02 with EPB inserted
 *   2D 07              FPA SEI msg type 45 size 7
 *   81 81 1C 00 40 01 20   V_G
 *   80                 SEI RBSP trailing bits
 */
static const uint8_t EXP_COMBINED_NAL[] = {
    0x06,
    0xC8, 0x04,
    0x13, 0x00, 0x00, 0x03, 0x02,
    0x2D, 0x07,
    0x81, 0x81, 0x1C, 0x00, 0x40, 0x01, 0x20,
    0x80
};

static void add_raw_sei(h264_stream_t* h, int type, const uint8_t* data, int size)
{
    sei_t* s = sei_new();
    s->payloadType = type;
    s->payloadSize = size;
    s->data = (uint8_t*)malloc((size_t)size);
    memcpy(s->data, data, (size_t)size);
    h->num_seis++;
    h->seis = (sei_t**)realloc(h->seis, (size_t)h->num_seis * sizeof(sei_t*));
    h->seis[h->num_seis - 1] = s;
    h->sei = s;
}

/* ------------------------------------------------------------------ */
/* Part 1: byte vector codec checks                                    */
/* ------------------------------------------------------------------ */

static void check_vector_case(const char* name, const fpa_message_t* m,
                              const uint8_t* expected, size_t expected_len)
{
    uint8_t enc[128];
    size_t enc_len = 0;
    fpa_message_t decoded;
    uint8_t reenc[128];
    size_t reenc_len = 0;

    printf("  vector %s:\n", name);

    CHECK_RC(fpa_message_encode_buf(m, enc, sizeof(enc), &enc_len), FPA_OK);
    CHECK(enc_len == expected_len);
    CHECK(!memcmp(enc, expected, expected_len));
    print_vector_line(name, enc, enc_len);

    CHECK_RC(fpa_message_decode(expected, expected_len, &decoded), FPA_OK);
    CHECK(fpa_message_equal(&decoded, m));

    CHECK_RC(fpa_message_encode_buf(&decoded, reenc, sizeof(reenc), &reenc_len), FPA_OK);
    CHECK(reenc_len == expected_len);
    CHECK(!memcmp(reenc, expected, expected_len));
}

static void test_vectors(const fpa_message_t* M_G, const fpa_message_t* M_N,
                         const fpa_message_t* M_C, const fpa_message_t* M_E3,
                         const fpa_message_t* M_E4, const fpa_message_t* M_BAD)
{
    fpa_message_t xs, xt;
    uint8_t enc[128];
    size_t len = 0;

    printf("\n=== Part 1: locked D.1.26 byte vectors (encode/decode/round-trip) ===\n");

    check_vector_case("G",   M_G,   V_G,   sizeof(V_G));
    check_vector_case("N",   M_N,   V_N,   sizeof(V_N));
    check_vector_case("C",   M_C,   V_C,   sizeof(V_C));
    check_vector_case("E3",  M_E3,  V_E3,  sizeof(V_E3));
    check_vector_case("E4",  M_E4,  V_E4,  sizeof(V_E4));
    check_vector_case("BAD", M_BAD, V_BAD, sizeof(V_BAD));

    /* Independent encoder cross-check: x264 reference payloads. */
    CHECK_RC(fpa_message_decode(V_X264_SBS, sizeof(V_X264_SBS), &xs), FPA_OK);
    CHECK(xs.arrangement_id == 0);
    CHECK(xs.cancel_flag == 0);
    CHECK(xs.arrangement_type == 3);
    CHECK(xs.quincunx_sampling_flag == 0);
    CHECK(xs.content_interpretation_type == 1);
    CHECK(xs.grid_present == 1);
    CHECK(xs.frame0_grid_position_x == 0 && xs.frame0_grid_position_y == 0);
    CHECK(xs.frame1_grid_position_x == 0 && xs.frame1_grid_position_y == 0);
    CHECK(xs.reserved_byte == 0);
    CHECK(xs.repetition_period == 1);
    CHECK(xs.extension_flag == 0);
    CHECK_RC(fpa_message_encode_buf(&xs, enc, sizeof(enc), &len), FPA_OK);
    CHECK(len == sizeof(V_X264_SBS));
    CHECK(!memcmp(enc, V_X264_SBS, sizeof(V_X264_SBS)));
    print_vector_line("X264SBS", enc, len);

    CHECK_RC(fpa_message_decode(V_X264_TAB, sizeof(V_X264_TAB), &xt), FPA_OK);
    CHECK(xt.arrangement_id == 0);
    CHECK(xt.arrangement_type == 4);
    CHECK(xt.content_interpretation_type == 1);
    CHECK(xt.repetition_period == 1);
    CHECK_RC(fpa_message_encode_buf(&xt, enc, sizeof(enc), &len), FPA_OK);
    CHECK(len == sizeof(V_X264_TAB));
    CHECK(!memcmp(enc, V_X264_TAB, sizeof(V_X264_TAB)));
    print_vector_line("X264TAB", enc, len);
}

/* ------------------------------------------------------------------ */
/* Part 2: h264bitstream write/read + unknown neighbor preservation    */
/* ------------------------------------------------------------------ */

static void test_nal_roundtrip(const fpa_message_t* M_G)
{
    h264_stream_t* wh;
    h264_stream_t* rh;
    uint8_t out[512];
    uint8_t out2[512];
    int written, written2, read_back;
    fpa_message_t decoded_g;
    uint8_t* reencoded = NULL;
    size_t reencoded_len = 0;
    static const uint8_t unknown_payload[4] = { 0x13, 0x00, 0x00, 0x02 };
    static const uint8_t unknown_framing[7] =
        { 0xC8, 0x04, 0x13, 0x00, 0x00, 0x03, 0x02 };

    printf("\n=== Part 2: h264bitstream NAL round-trip with raw unknown neighbor ===\n");

    wh = h264_new();
    CHECK(wh != NULL);
    wh->nal->nal_unit_type = NAL_UNIT_TYPE_SEI;
    wh->nal->nal_ref_idc = 0;

    /* The original unknown/raw SEI message from task_support/sei_probe.c. */
    add_raw_sei(wh, 200, unknown_payload, (int)sizeof(unknown_payload));

    /* Our typed FPA message, appended after it. */
    CHECK_RC(fpa_sei_append(wh, M_G), FPA_OK);
    CHECK(wh->num_seis == 2);

    memset(out, 0xCC, sizeof(out));
    written = write_nal_unit(wh, out, (int)sizeof(out));
    printf("  write_nal_unit returned %d bytes (library emits one leading 0x00)\n", written);
    CHECK(written == (int)sizeof(EXP_COMBINED_NAL) + 1);
    CHECK(out[0] == 0x00);
    CHECK(!memcmp(out + 1, EXP_COMBINED_NAL, sizeof(EXP_COMBINED_NAL)));
    CHECK(mem_find(out + 1, written - 1, unknown_framing, sizeof(unknown_framing)));
    printf("  hand-built NAL matches write output byte-for-byte (%u NAL bytes);\n",
           (unsigned)sizeof(EXP_COMBINED_NAL));
    printf("  unknown message framing C8 04 13 00 00 03 02 preserved verbatim.\n");
    h264_free(wh);

    /* Read the produced NAL back through the library. */
    rh = h264_new();
    CHECK(rh != NULL);
    read_back = read_nal_unit(rh, out + 1, written - 1);
    CHECK(read_back > 0);
    CHECK(rh->num_seis == 2);
    CHECK(rh->seis[0]->payloadType == 200);
    CHECK(rh->seis[0]->payloadSize == 4);
    CHECK(rh->seis[0]->data != NULL);
    CHECK(!memcmp(rh->seis[0]->data, unknown_payload, sizeof(unknown_payload)));
    CHECK(fpa_sei_is_fpa(rh->seis[1]));
    CHECK_RC(fpa_sei_decode(rh->seis[1], &decoded_g), FPA_OK);
    CHECK(fpa_message_equal(&decoded_g, M_G));
    printf("  read-back: seis[0]=type200 raw payload 13 00 00 02 (legacy data access);\n");
    printf("             seis[1]=type45 FPA ID0 SBS grid period1 decoded identically.\n");

    /* Rewrite from the typed struct (replace only the FPA raw buffer). */
    CHECK_RC(fpa_message_encode(&decoded_g, &reencoded, &reencoded_len), FPA_OK);
    CHECK(reencoded_len == sizeof(V_G));
    CHECK(!memcmp(reencoded, V_G, sizeof(V_G)));
    free(rh->seis[1]->data);
    rh->seis[1]->data = reencoded;
    rh->seis[1]->payloadSize = (int)reencoded_len;

    memset(out2, 0xDD, sizeof(out2));
    written2 = write_nal_unit(rh, out2, (int)sizeof(out2));
    CHECK(written2 == (int)sizeof(EXP_COMBINED_NAL) + 1);
    CHECK(!memcmp(out2 + 1, EXP_COMBINED_NAL, sizeof(EXP_COMBINED_NAL)));
    CHECK(mem_find(out2 + 1, written2 - 1, unknown_framing, sizeof(unknown_framing)));
    printf("  typed re-encode + rewrite reproduces the identical NAL and the\n");
    printf("  adjacent unknown message is still byte-for-byte unchanged.\n");

    h264_free(rh);
}

/* ------------------------------------------------------------------ */
/* Part 3: hand-computable I/P/B reorder scenario, two arrangement IDs */
/* ------------------------------------------------------------------ */

#define CVS_SCENE 1u

typedef struct
{
    int poc;
    const char* pic;
    int id0_valid, id0_type, id0_interp, id0_oneshot;
    int id1_valid, id1_type, id1_interp, id1_oneshot, id1_cancelled;
    int disp_valid, disp_id, disp_type;
} expected_row_t;

/*
 * Hand-computed truth table for presentation POC 0..7:
 *
 *  POC 0 I: ID0 SBS(type3, frame0=L, grid, period1) takes effect.
 *  POC 1 B: ID0 persists (SBS).
 *  POC 2 B: ID0 persists (SBS).
 *  POC 3 B: ID0 persists (SBS).
 *  POC 4 P: ID1 TAB(type4, quincunx/no-grid, frame0=R, period0) is the
 *           cut message -- applies only at POC 4; display picks ID1.
 *  POC 5 P: ID1 TAB with grid, period1 replaces the period-0 message;
 *           ID0 SBS is still alive but ID1 is newest.
 *  POC 6 B: ID1 SBS with grid, period0 replaces the persistent TAB;
 *           applies only at POC 6.
 *  POC 7 I: ID1 cancel takes effect (ID1 inactive; its expired period-0
 *           state must not restore the POC-5 TAB); ID0 SBS is untouched
 *           by the ID1 cancellation and becomes the display layout.
 */
static const expected_row_t EXPECTED[8] = {
    { 0, "I",  1, 3, 1, 0,  0, 0, 0, 0, 0,  1, 0, 3 },
    { 1, "B",  1, 3, 1, 0,  0, 0, 0, 0, 0,  1, 0, 3 },
    { 2, "B",  1, 3, 1, 0,  0, 0, 0, 0, 0,  1, 0, 3 },
    { 3, "B",  1, 3, 1, 0,  0, 0, 0, 0, 0,  1, 0, 3 },
    { 4, "P",  1, 3, 1, 0,  1, 4, 2, 1, 0,  1, 1, 4 },
    { 5, "P",  1, 3, 1, 0,  1, 4, 2, 0, 0,  1, 1, 4 },
    { 6, "B",  1, 3, 1, 0,  1, 3, 1, 1, 0,  1, 1, 3 },
    { 7, "I",  1, 3, 1, 0,  0, 0, 0, 0, 1,  1, 0, 3 }
};

typedef struct
{
    int dec_poc;
    int pres_poc;
    const char* pic;
    const fpa_message_t* msg;  /* NULL for AUs without FPA */
} au_t;

static void print_decision_cell(char* buf, size_t cap, const fpa_decision_t* d)
{
    if (!d->valid)
    {
        if (d->cancelled)
            snprintf(buf, cap, "CANCELLED");
        else
            snprintf(buf, cap, "-");
        return;
    }
    snprintf(buf, cap, "%s t=%u %s p=%u%s",
             layout_name(d->layout), d->arrangement_type,
             interp_name(d->left_view_is_frame0), d->repetition_period,
             d->one_shot ? "(one)" : "");
}

static int decisions_key_equal(const fpa_decision_t* a, const fpa_decision_t* b)
{
    return a->valid == b->valid &&
           a->cancelled == b->cancelled &&
           a->arrangement_id == b->arrangement_id &&
           a->layout == b->layout &&
           a->arrangement_type == b->arrangement_type &&
           a->content_interpretation_type == b->content_interpretation_type &&
           a->left_view_is_frame0 == b->left_view_is_frame0 &&
           a->grid_present == b->grid_present &&
           a->frame0_grid_position_x == b->frame0_grid_position_x &&
           a->frame0_grid_position_y == b->frame0_grid_position_y &&
           a->frame1_grid_position_x == b->frame1_grid_position_x &&
           a->frame1_grid_position_y == b->frame1_grid_position_y &&
           a->repetition_period == b->repetition_period &&
           a->one_shot == b->one_shot &&
           a->source_dec_poc == b->source_dec_poc &&
           a->source_pres_poc == b->source_pres_poc;
}

/* Drive a resolver through presentation order and check the truth table. */
static void check_table(fpa_resolver_t* r, uint64_t cvs, const char* tag,
                        fpa_decision_t* store_disp,
                        fpa_decision_t* store_id0,
                        fpa_decision_t* store_id1)
{
    int p;
    printf("  [%s]\n", tag);
    printf("   POC PIC | ID0 conclusion                | ID1 conclusion                | DISPLAY\n");
    for (p = 0; p < 8; p++)
    {
        const expected_row_t* e = &EXPECTED[p];
        fpa_decision_t d, d0, d1;
        char c0[64], c1[64], cd[64];

        CHECK_RC(fpa_resolver_present(r, cvs, p, &d), FPA_OK);
        CHECK_RC(fpa_resolver_query_id(r, cvs, p, 0, &d0), FPA_OK);
        CHECK_RC(fpa_resolver_query_id(r, cvs, p, 1, &d1), FPA_OK);

        CHECK(d0.valid == e->id0_valid);
        if (e->id0_valid)
        {
            CHECK(d0.arrangement_type == e->id0_type);
            CHECK(d0.content_interpretation_type == e->id0_interp);
            CHECK(d0.one_shot == e->id0_oneshot);
        }
        CHECK(d1.valid == e->id1_valid);
        CHECK(d1.cancelled == e->id1_cancelled);
        if (e->id1_valid)
        {
            CHECK(d1.arrangement_type == e->id1_type);
            CHECK(d1.content_interpretation_type == e->id1_interp);
            CHECK(d1.one_shot == e->id1_oneshot);
        }
        CHECK(d.valid == e->disp_valid);
        CHECK(d.arrangement_id == (uint32_t)e->disp_id);
        if (e->disp_valid)
        {
            CHECK(d.arrangement_type == e->disp_type);
        }

        print_decision_cell(c0, sizeof(c0), &d0);
        print_decision_cell(c1, sizeof(c1), &d1);
        print_decision_cell(cd, sizeof(cd), &d);
        printf("   %3d %s  | %-30s | %-30s | id=%u %s\n",
               p, e->pic, c0, c1, d.arrangement_id, cd);

        if (store_disp) store_disp[p] = d;
        if (store_id0)  store_id0[p] = d0;
        if (store_id1)  store_id1[p] = d1;
    }
}

/* Build one SEI NAL (with the library) for an AU's messages and read it
 * back with the shared reader, returning the typed FPA messages. */
static int e2e_collect_au(h264_stream_t* reader, const au_t* au,
                          fpa_message_t* out_msgs, int max_msgs)
{
    uint8_t nal[256];
    h264_stream_t* writer;
    int written, nal_len, k, nf = 0;

    if (au->msg == NULL) return 0;

    writer = h264_new();
    CHECK(writer != NULL);
    writer->nal->nal_unit_type = NAL_UNIT_TYPE_SEI;
    writer->nal->nal_ref_idc = 0;
    CHECK_RC(fpa_sei_append(writer, au->msg), FPA_OK);

    written = write_nal_unit(writer, nal, (int)sizeof(nal));
    h264_free(writer);
    CHECK(written > 1);
    nal_len = written - 1;  /* library output has the leading 0x00 convention */

    /* read_nal_unit returns the consumed NAL length (>0) on success. */
    CHECK(read_nal_unit(reader, nal + 1, nal_len) > 0);
    for (k = 0; k < reader->num_seis; k++)
    {
        if (fpa_sei_is_fpa(reader->seis[k]))
        {
            CHECK(nf < max_msgs);
            CHECK_RC(fpa_sei_decode(reader->seis[k], &out_msgs[nf]), FPA_OK);
            nf++;
        }
    }
    return nf;
}

static void test_scenario(const fpa_message_t* M_G, const fpa_message_t* M_N,
                          const fpa_message_t* M_C, const fpa_message_t* M_E3,
                          const fpa_message_t* M_E4, const fpa_message_t* M_BAD)
{
    /* Decode/NAL order with B-frame reordering (hand computable). */
    const au_t feed_order[8] = {
        { 0, 0, "I", M_G   },  /* ID0 SBS grid period1 (old scene)      */
        { 4, 4, "P", M_N   },  /* cut anchor decoded early: ID1 TAB p0  */
        { 1, 1, "B", NULL  },
        { 2, 2, "B", NULL  },
        { 5, 5, "P", M_E3  },  /* ID1 TAB grid period1 replacement      */
        { 3, 3, "B", NULL  },
        { 6, 6, "B", M_E4  },  /* ID1 SBS grid period0 one-frame        */
        { 7, 7, "I", M_C   }   /* ID1 cancel                            */
    };
    const au_t* pres_order[8];
    fpa_resolver_t* rA, *rB, *rE;
    h264_stream_t* reader;
    fpa_decision_t dispA[8], id0A[8], id1A[8];
    fpa_decision_t dispB[8], id0B[8], id1B[8];
    fpa_decision_t dispE[8], id0E[8], id1E[8];
    int i, p;

    printf("\n=== Part 3: I/P/B reorder scenario, two Arrangement IDs (cvs=%llu) ===\n",
           (unsigned long long)CVS_SCENE);
    printf("  Decode/NAL feed order (B reorder):\n");
    for (i = 0; i < 8; i++)
    {
        const au_t* a = &feed_order[i];
        printf("   feed#%d dec_poc=%d pres_poc=%d pic=%s%s\n",
               i + 1, a->dec_poc, a->pres_poc, a->pic,
               a->msg ? "  -> FPA message" : "  (no FPA)");
    }
    printf("  Presentation consumption order (increasing POC):\n");
    printf("   POC 0(I) 1(B) 2(B) 3(B) 4(P) 5(P) 6(B) 7(I)\n");

    /* Map POC -> AU for the presentation-order run. */
    for (p = 0; p < 8; p++)
    {
        pres_order[p] = NULL;
        for (i = 0; i < 8; i++)
        {
            if (feed_order[i].pres_poc == p) pres_order[p] = &feed_order[i];
        }
        CHECK(pres_order[p] != NULL);
    }

    /* Run A: decode-order feeds of typed structs. */
    rA = fpa_resolver_new();
    CHECK(rA != NULL);
    for (i = 0; i < 8; i++)
    {
        const au_t* a = &feed_order[i];
        CHECK_RC(fpa_resolver_feed_au(rA, CVS_SCENE, a->dec_poc, a->pres_poc,
                                       a->msg, a->msg ? 1 : 0), FPA_OK);
    }
    check_table(rA, CVS_SCENE, "run A: decode-order feed, typed messages",
                dispA, id0A, id1A);

    /* Run B: same events fed in presentation order; results must match. */
    rB = fpa_resolver_new();
    CHECK(rB != NULL);
    for (p = 0; p < 8; p++)
    {
        const au_t* a = pres_order[p];
        CHECK_RC(fpa_resolver_feed_au(rB, CVS_SCENE, a->dec_poc, a->pres_poc,
                                       a->msg, a->msg ? 1 : 0), FPA_OK);
    }
    check_table(rB, CVS_SCENE, "run B: presentation-order feed (order independence)",
                dispB, id0B, id1B);
    for (p = 0; p < 8; p++)
    {
        CHECK(decisions_key_equal(&dispA[p], &dispB[p]));
        CHECK(decisions_key_equal(&id0A[p], &id0B[p]));
        CHECK(decisions_key_equal(&id1A[p], &id1B[p]));
    }

    /* Run E: full chain through h264bitstream write/read. */
    rE = fpa_resolver_new();
    CHECK(rE != NULL);
    reader = h264_new();
    CHECK(reader != NULL);
    for (i = 0; i < 8; i++)
    {
        fpa_message_t extracted[2];
        int nf;
        const au_t* a = &feed_order[i];
        nf = e2e_collect_au(reader, a, extracted, 2);
        if (a->msg) CHECK(nf == 1);
        CHECK_RC(fpa_resolver_feed_au(rE, CVS_SCENE, a->dec_poc, a->pres_poc,
                                      nf ? extracted : NULL, nf), FPA_OK);
    }
    h264_free(reader);
    check_table(rE, CVS_SCENE, "run E: h264bitstream write/read -> typed decode -> resolver",
                dispE, id0E, id1E);
    for (p = 0; p < 8; p++)
    {
        CHECK(decisions_key_equal(&dispA[p], &dispE[p]));
        CHECK(decisions_key_equal(&id0A[p], &id0E[p]));
        CHECK(decisions_key_equal(&id1A[p], &id1E[p]));
    }

    /* ---- Part 4 invariants, using run A's frozen conclusions ---- */
    printf("\n=== Part 4: ordering and state invariants ===\n");

    /* 4a. A late feed targeting already-delivered POC 2 cannot rewrite it. */
    {
        fpa_message_t late = *M_E3;
        fpa_decision_t q;
        CHECK_RC(fpa_resolver_feed_au(rA, CVS_SCENE, 2, 2, &late, 1), FPA_OK);
        CHECK(fpa_resolver_pending_events(rA) == 1);
        CHECK_RC(fpa_resolver_query_id(rA, CVS_SCENE, 2, 1, &q), FPA_OK);
        CHECK(decisions_key_equal(&q, &id1A[2]));   /* still inactive */
        CHECK_RC(fpa_resolver_present(rA, CVS_SCENE, 2, &q), FPA_OK);
        CHECK(decisions_key_equal(&q, &dispA[2]));  /* frozen SBS/ID0 */
        /* Advancing to POC 8 does not consume the stale POC-2 event. */
        CHECK_RC(fpa_resolver_present(rA, CVS_SCENE, 8, &q), FPA_OK);
        CHECK(q.valid == 1 && q.arrangement_id == 0 && q.arrangement_type == 3);
        CHECK(fpa_resolver_pending_events(rA) == 1);
        printf("  4a late event for delivered POC2: cached conclusions unchanged;\n");
        printf("      stale event stays staged and cannot affect later POCs.\n");
    }

    /* 4b. Unsupported repetition_period is rejected, valid siblings staged. */
    {
        fpa_resolver_t* r2 = fpa_resolver_new();
        fpa_resolver_t* r3 = fpa_resolver_new();
        fpa_message_t good_id3 = *M_G;
        fpa_message_t batch[2];
        fpa_decision_t d, d2, d3;

        good_id3.arrangement_id = 3;
        batch[0] = *M_BAD;          /* ID2 period 2 -> unsupported */
        batch[1] = good_id3;        /* ID3 period 1 -> valid */

        CHECK_RC(fpa_resolver_feed_au(r2, 9, 0, 0, M_BAD, 1),
                 FPA_ERR_UNSUPPORTED_PERIOD);
        CHECK_RC(fpa_resolver_feed_au(r2, 9, 0, 0, batch, 2),
                 FPA_ERR_UNSUPPORTED_PERIOD);
        CHECK_RC(fpa_resolver_present(r2, 9, 0, &d), FPA_OK);
        CHECK(d.valid == 1 && d.arrangement_id == 3 && d.arrangement_type == 3);
        CHECK_RC(fpa_resolver_query_id(r2, 9, 0, 2, &d2), FPA_OK);
        CHECK(d2.valid == 0);
        CHECK_RC(fpa_resolver_query_id(r2, 9, 0, 3, &d3), FPA_OK);
        CHECK(d3.valid == 1 && d3.arrangement_type == 3);

        CHECK_RC(fpa_resolver_feed_au(r3, 10, 0, 0, M_BAD, 1),
                 FPA_ERR_UNSUPPORTED_PERIOD);
        CHECK_RC(fpa_resolver_present(r3, 10, 0, &d), FPA_OK);
        CHECK(d.valid == 0);
        fpa_resolver_free(r2);
        fpa_resolver_free(r3);
        printf("  4b repetition_period=2 returns FPA_ERR_UNSUPPORTED_PERIOD and is\n");
        printf("      never applied; valid messages in the same AU are still staged.\n");
    }

    /* 4c. period-0 expiry must not restore an earlier persistent same-ID msg. */
    {
        fpa_resolver_t* r4 = fpa_resolver_new();
        fpa_message_t old_persistent = make_fpa(5, 0, 3, 0, 1, 1, 0, 0, 1, 0, 1);
        fpa_message_t later_one_shot = make_fpa(5, 0, 4, 0, 1, 1, 0, 0, 1, 0, 0);
        fpa_decision_t d;

        CHECK_RC(fpa_resolver_feed_au(r4, 11, 0, 0, &old_persistent, 1), FPA_OK);
        CHECK_RC(fpa_resolver_present(r4, 11, 0, &d), FPA_OK);
        CHECK(d.valid && d.arrangement_id == 5 && d.arrangement_type == 3);

        CHECK_RC(fpa_resolver_present(r4, 11, 1, &d), FPA_OK);
        CHECK(d.valid && d.arrangement_type == 3);   /* period 1 persists */

        CHECK_RC(fpa_resolver_feed_au(r4, 11, 2, 2, &later_one_shot, 1), FPA_OK);
        CHECK_RC(fpa_resolver_present(r4, 11, 2, &d), FPA_OK);
        CHECK(d.valid && d.arrangement_type == 4 && d.one_shot == 1);

        CHECK_RC(fpa_resolver_present(r4, 11, 3, &d), FPA_OK);
        CHECK(d.valid == 0);                         /* one-shot expired... */
        {
            fpa_decision_t d5;
            CHECK_RC(fpa_resolver_query_id(r4, 11, 3, 5, &d5), FPA_OK);
            CHECK(d5.valid == 0);                    /* ...old SBS not restored */
        }
        fpa_resolver_free(r4);
        printf("  4c same-ID period-0 replacement expires to empty; the earlier\n");
        printf("      period-1 message is never restored.\n");
    }

    /* 4d. Switching cvs_id clears the previous sequence. */
    {
        fpa_message_t cvs2_msg = make_fpa(0, 0, 4, 0, 1, 1, 0, 0, 1, 0, 1);
        fpa_decision_t d;
        CHECK_RC(fpa_resolver_feed_au(rA, 2, 0, 0, &cvs2_msg, 1), FPA_OK);
        CHECK_RC(fpa_resolver_present(rA, 2, 0, &d), FPA_OK);
        CHECK(d.valid == 1 && d.arrangement_id == 0 && d.arrangement_type == 4);
        /* Back to cvs 1: its state was cleared by the switch. */
        CHECK_RC(fpa_resolver_present(rA, CVS_SCENE, 7, &d), FPA_OK);
        CHECK(d.valid == 0);
        fpa_resolver_reset(rA);
        CHECK(fpa_resolver_delivered_pocs(rA) == 0);
        printf("  4d cvs_id switch (1 -> 2) clears sequence 1; switching back sees\n");
        printf("      an empty sequence; fpa_resolver_reset() drops all caches.\n");
    }

    fpa_resolver_free(rA);
    fpa_resolver_free(rB);
    fpa_resolver_free(rE);
}

int main(void)
{
    fpa_message_t M_G   = make_fpa(0, 0, 3, 0, 1, 1, 0, 0, 1, 0, 1);
    fpa_message_t M_N   = make_fpa(1, 0, 4, 1, 2, 0, 0, 0, 0, 0, 0);
    fpa_message_t M_C   = make_fpa(1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    fpa_message_t M_E3  = make_fpa(1, 0, 4, 0, 2, 1, 0, 0, 1, 0, 1);
    fpa_message_t M_E4  = make_fpa(1, 0, 3, 0, 1, 1, 0, 0, 1, 0, 0);
    fpa_message_t M_BAD = make_fpa(2, 0, 3, 0, 1, 1, 0, 0, 1, 0, 2);

    printf("FPA_DEMO h264bitstream Frame Packing Arrangement D.1.26 self-test\n");
    printf("Library SEI baseline regression is separate: task_support/baseline.sh\n");

    test_vectors(&M_G, &M_N, &M_C, &M_E3, &M_E4, &M_BAD);
    test_nal_roundtrip(&M_G);
    test_scenario(&M_G, &M_N, &M_C, &M_E3, &M_E4, &M_BAD);

    if (g_failures != 0)
    {
        printf("\nFPA_DEMO_FAIL failures=%d\n", g_failures);
        return 1;
    }

    printf("\nAll FPA vector, NAL round-trip, scenario and invariant checks passed.\n");
    printf("FPA_DEMO_OK vectors=8 scenario_pocs=8 runs=3 invariants=4\n");
    return 0;
}
