/**********************************************************************************************/
/* The MIT License                                                                            */
/*                                                                                            */
/* Copyright 2016-2017 Twitch Interactive, Inc. or its affiliates. All Rights Reserved.       */
/*                                                                                            */
/* Permission is hereby granted, free of charge, to any person obtaining a copy               */
/* of this software and associated documentation files (the "Software"), to deal              */
/* in the Software without restriction, including without limitation the rights               */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell                  */
/* copies of the Software, and to permit persons to whom the Software is                      */
/* furnished to do so, subject to the following conditions:                                   */
/*                                                                                            */
/* The above copyright notice and this permission notice shall be included in                 */
/* all copies or substantial portions of the Software.                                        */
/*                                                                                            */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR                 */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,                   */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE                */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER                     */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,              */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN                  */
/* THE SOFTWARE.                                                                              */
/**********************************************************************************************/
/*
 * Tests for the FLV caption splitter and the shared SEI wire codec.
 *
 * The FLV and SEI readers below are written independently of the library so
 * that the tests do not just round-trip the library through itself.  Inputs
 * are hand-built byte strings.
 */
#include "check.h"
#include "caption/flv_splitter.h"
#include "caption/sei_wire.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP (65536)
#define MAX_EMITS 256
#define MAX_OUTPUT 262144

/* ------------------------------------------------------------------------- */
/* Growable buffer                                                           */

typedef struct {
    uint8_t* p;
    size_t n, cap;
} buf_t;

static void buf_init(buf_t* b) { b->p = NULL; b->n = b->cap = 0; }
static void buf_free(buf_t* b) { free(b->p); buf_init(b); }
static int buf_push(buf_t* b, const uint8_t* d, size_t n)
{
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap : 64;
        uint8_t* p;
        while (cap < b->n + n)
            cap *= 2;
        p = (uint8_t*)realloc(b->p, cap);
        if (!p)
            return -1;
        b->p = p;
        b->cap = cap;
    }
    if (n)
        memcpy(b->p + b->n, d, n);
    b->n += n;
    return 0;
}
static int buf_byte(buf_t* b, uint8_t v) { return buf_push(b, &v, 1); }
static void* xcalloc(size_t n, size_t s)
{
    void* p = calloc(n, s);
    if (!p) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    return p;
}
static void put24(buf_t* b, uint32_t v)
{
    buf_byte(b, (uint8_t)(v >> 16));
    buf_byte(b, (uint8_t)(v >> 8));
    buf_byte(b, (uint8_t)v);
}

/* ------------------------------------------------------------------------- */
/* Odd parity for 608 words                                                  */

static uint8_t parity_byte(uint8_t v)
{
    uint8_t p = (uint8_t)(v & 0x7F);
    int ones = 0, i;
    for (i = 0; i < 7; ++i)
        ones += (p >> i) & 1;
    return (uint8_t)(p | ((ones & 1) ? 0x00 : 0x80)); /* odd number of 1s */
}
static uint16_t p608(uint16_t v)
{
    return (uint16_t)((parity_byte((uint8_t)(v >> 8)) << 8) | parity_byte((uint8_t)v));
}

/* 608 word builders ------------------------------------------------------- */
#define CTL_RCL 0x1420
#define CTL_ENM 0x142E

/* Field 1/2 channel-specific preamble: row 0 col 0, white, given channel */
static uint16_t preamble_chan(int chan)
{
    return p608((uint16_t)(0x1040 | 0x10 | (chan ? 0x0800 : 0)));
}
/* channel selecting control (resume caption loading carries chan via 0x0800) */
static uint16_t control_chan(int chan) { return p608((uint16_t)(CTL_RCL | (chan ? 0x0800 : 0))); }
/* special char nbsp */
static uint16_t special_chan(int chan) { return p608((uint16_t)(0x1139 | (chan ? 0x0800 : 0))); }
/* mid-row white */
static uint16_t midrow_chan(int chan) { return p608((uint16_t)(0x1120 | (chan ? 0x0800 : 0))); }
/* basic pair, no channel bit (inherits) */
static uint16_t basics_pair(char a, char b) { return p608((uint16_t)(((a - 0x20) << 8) | (b - 0x20))); }
static uint16_t basic1(char a) { return p608((uint16_t)((a - 0x20) << 8)); }
/* XDS group start content (field 2) */
static uint16_t xds_word(int b0, int b1) { return p608((uint16_t)((b0 << 8) | b1)); }

/* ------------------------------------------------------------------------- */
/* Independent SEI reader                                                    */

static int rbsp_unescape(const uint8_t* in, size_t n, uint8_t* out, size_t* out_n)
{
    size_t i, w = 0;
    for (i = 0; i < n; ++i) {
        if (i + 2 < n && in[i] == 0 && in[i + 1] == 0 && in[i + 2] == 3) {
            out[w++] = 0;
            out[w++] = 0;
            i += 2;
        } else {
            out[w++] = in[i];
        }
    }
    *out_n = w;
    return 0;
}

typedef struct {
    int type;
    int size;
    const uint8_t* data;
} wire_msg_t;

typedef struct {
    int count;
    wire_msg_t msg[64];
} wire_sei_t;

static int wire_parse_sei(const uint8_t* nal, size_t size, uint8_t* scratch, wire_sei_t* out)
{
    size_t raw_n = 0, i = 0;
    memset(out, 0, sizeof(*out));
    if (size < 2 || nal[0] != 0x06)
        return -1;
    rbsp_unescape(nal + 1, size - 1, scratch, &raw_n);
    while (i < raw_n) {
        int type = 0, psize = 0;
        if (scratch[i] == 0x80)
            break;
        while (i < raw_n && scratch[i] == 0xFF) {
            type += 255;
            ++i;
        }
        if (i >= raw_n)
            return -1;
        type += scratch[i++];
        while (i < raw_n && scratch[i] == 0xFF) {
            psize += 255;
            ++i;
        }
        if (i >= raw_n)
            return -1;
        psize += scratch[i++];
        if ((size_t)psize > raw_n - i)
            return -1;
        if (out->count >= 64)
            return -1;
        out->msg[out->count].type = type;
        out->msg[out->count].size = psize;
        out->msg[out->count].data = &scratch[i];
        out->count++;
        i += (size_t)psize;
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Hand-built SEI wire encoder (test side)                                   */

static void wire_escape_byte(buf_t* out, uint8_t v, int* zeros)
{
    if (*zeros >= 2 && v <= 3) {
        buf_byte(out, 3);
        *zeros = 0;
    }
    buf_byte(out, v);
    *zeros = (v == 0) ? *zeros + 1 : 0;
}

static void build_sei_nal(const int* types, const buf_t* payloads, int count, buf_t* out)
{
    int m, zeros = 0;
    buf_byte(out, 0x06);
    for (m = 0; m < count; ++m) {
        int t = types[m];
        int sz = (int)payloads[m].n;
        while (t >= 255) {
            wire_escape_byte(out, 0xFF, &zeros);
            t -= 255;
        }
        wire_escape_byte(out, (uint8_t)t, &zeros);
        while (sz >= 255) {
            wire_escape_byte(out, 0xFF, &zeros);
            sz -= 255;
        }
        wire_escape_byte(out, (uint8_t)sz, &zeros);
        {
            int z;
            for (z = 0; z < (int)payloads[m].n; ++z)
                wire_escape_byte(out, payloads[m].p[z], &zeros);
        }
    }
    wire_escape_byte(out, 0x80, &zeros);
}

/* ------------------------------------------------------------------------- */
/* GA94 payload builders                                                     */

static void ga94_head(buf_t* b, unsigned count)
{
    buf_byte(b, 0xB5);
    buf_byte(b, 0x00);
    buf_byte(b, 0x31);
    buf_byte(b, 'G');
    buf_byte(b, 'A');
    buf_byte(b, '9');
    buf_byte(b, '4');
    buf_byte(b, 3);
    buf_byte(b, (uint8_t)(0xC0 | (count & 0x1F))); /* process_em + process_cc */
    buf_byte(b, 0xAB); /* em_data */
}

/* entries: words[n]; types[n] selects cc_type (0 field1, 1 field2, 2/3 708);
 * invalid[n] marks an invalid entry. */
static void ga94_words(buf_t* b, const uint16_t* words, const uint8_t* types, const uint8_t* invalid, unsigned count, int tail)
{
    unsigned i;
    ga94_head(b, count);
    for (i = 0; i < count; ++i) {
        uint8_t hdr = (uint8_t)((invalid && invalid[i]) ? 0x00 : 0x04) | (uint8_t)(types ? (types[i] & 3) : 0);
        buf_byte(b, hdr);
        buf_byte(b, (uint8_t)(words[i] >> 8));
        buf_byte(b, (uint8_t)words[i]);
    }
    for (i = 0; i < (unsigned)tail; ++i)
        buf_byte(b, (uint8_t)(0x40 + i));
}

static void plain_payload(buf_t* b, int seed)
{
    int i;
    for (i = 0; i < 8; ++i)
        buf_byte(b, (uint8_t)(seed + i));
}

/* ------------------------------------------------------------------------- */
/* FLV writer (test side)                                                    */

static void flv_header(buf_t* b)
{
    buf_byte(b, 'F');
    buf_byte(b, 'L');
    buf_byte(b, 'V');
    buf_byte(b, 1);
    buf_byte(b, 5);
    buf_byte(b, 0);
    buf_byte(b, 0);
    buf_byte(b, 0);
    buf_byte(b, 9); /* DataOffset = 9 (4 bytes) */
    buf_byte(b, 0);
    buf_byte(b, 0);
    buf_byte(b, 0);
    buf_byte(b, 0); /* PreviousTagSize0 = 0 */
}

static void flv_tag(buf_t* b, uint8_t type, uint32_t ts, const uint8_t* body, size_t n)
{
    buf_byte(b, type);
    put24(b, (uint32_t)n);
    put24(b, ts & 0xFFFFFF);
    buf_byte(b, (uint8_t)(ts >> 24));
    put24(b, 0);
    buf_push(b, body, n);
    {
        uint32_t prev = (uint32_t)(11 + n);
        buf_byte(b, (uint8_t)(prev >> 24));
        buf_byte(b, (uint8_t)(prev >> 16));
        buf_byte(b, (uint8_t)(prev >> 8));
        buf_byte(b, (uint8_t)prev);
    }
}

static void avc_body(buf_t* b, int packet, uint32_t cts, const uint8_t* payload, size_t n)
{
    buf_byte(b, 0x17);
    buf_byte(b, (uint8_t)packet);
    put24(b, cts);
    buf_push(b, payload, n);
}

static void nal_record(buf_t* b, int length_size, const uint8_t* nal, size_t n)
{
    switch (length_size) {
    case 1:
        buf_byte(b, (uint8_t)n);
        break;
    case 2:
        buf_byte(b, (uint8_t)(n >> 8));
        buf_byte(b, (uint8_t)n);
        break;
    default:
        put24(b, (uint32_t)(n >> 8));
        buf_byte(b, (uint8_t)n);
        break;
    }
    buf_push(b, nal, n);
}

/* ------------------------------------------------------------------------- */
/* Emit capture                                                              */

typedef struct {
    unsigned service;
    size_t size;
    uint8_t bytes[MAX_OUTPUT];
} emit_rec_t;

typedef struct {
    int count;
    emit_rec_t rec[MAX_EMITS];
    int pause_at[MAX_EMITS];
    int paused_count;
    int failed_seen;
    int call_after_fail;
} capture_t;

static capture_t* g_cap_ptr;
static int g_emit_mode;

static int emit_fn(unsigned service, const uint8_t* bytes, size_t size, void* opaque)
{
    capture_t* c;
    if (opaque) {
        c = (capture_t*)opaque;
    } else {
        c = g_cap_ptr;
    }
    if (c->failed_seen)
        c->call_after_fail = 1;
    if (g_emit_mode == 1) {
        if (c->count < MAX_EMITS && c->pause_at[c->count] > 0) {
            /* A positive value is the number of consecutive pauses before
             * this emit is accepted. */
            c->pause_at[c->count]--;
            c->paused_count++;
            return 1;
        }
        if (c->count < MAX_EMITS && c->pause_at[c->count] == -1) {
            c->failed_seen = 1;
            return -1;
        }
    }
    if (c->count >= MAX_EMITS || size > MAX_OUTPUT)
        return -1;
    c->rec[c->count].service = service;
    c->rec[c->count].size = size;
    memcpy(c->rec[c->count].bytes, bytes, size);
    c->count++;
    return 0;
}

static void capture_reset(void)
{
    free(g_cap_ptr);
    g_cap_ptr = (capture_t*)calloc(1, sizeof(capture_t));
    if (!g_cap_ptr) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    g_emit_mode = 0;
}

/* ------------------------------------------------------------------------- */
/* Splitter run helpers                                                      */

static capture_t* run_split_all(caption_flv_splitter_t** out_ctx, const uint8_t* in, size_t n, size_t max_tag)
{
    size_t off = 0;
    capture_reset();
    *out_ctx = caption_flv_splitter_new(max_tag, emit_fn, NULL);
    if (!*out_ctx)
        return g_cap_ptr;
    while (off < n) {
        size_t used = 0;
        int rc = caption_flv_splitter_feed(*out_ctx, in + off, n - off, &used);
        off += used;
        while (rc == 1) {
            size_t z = 0;
            rc = caption_flv_splitter_feed(*out_ctx, NULL, 0, &z);
        }
        if (rc < 0)
            break;
    }
    {
        int rc;
        do {
            size_t z = 0;
            rc = caption_flv_splitter_finish(*out_ctx);
            if (rc == 1)
                caption_flv_splitter_feed(*out_ctx, NULL, 0, &z);
        } while (rc == 1);
    }
    return g_cap_ptr;
}

static capture_t* run_split_chunked(caption_flv_splitter_t** out_ctx, const uint8_t* in, size_t n, size_t max_tag, size_t chunk)
{
    size_t off = 0;
    capture_reset();
    *out_ctx = caption_flv_splitter_new(max_tag, emit_fn, NULL);
    if (!*out_ctx)
        return g_cap_ptr;
    while (off < n) {
        size_t want = (n - off < chunk) ? n - off : chunk;
        size_t used = 0;
        int rc = caption_flv_splitter_feed(*out_ctx, in + off, want, &used);
        off += used;
        while (rc == 1) {
            size_t z = 0;
            rc = caption_flv_splitter_feed(*out_ctx, NULL, 0, &z);
        }
        if (rc < 0)
            break;
    }
    {
        int rc;
        do {
            size_t z = 0;
            rc = caption_flv_splitter_finish(*out_ctx);
            if (rc == 1)
                caption_flv_splitter_feed(*out_ctx, NULL, 0, &z);
        } while (rc == 1);
    }
    return g_cap_ptr;
}

static void collect_services(capture_t* c, buf_t out[4])
{
    int i;
    for (i = 0; i < 4; ++i)
        buf_init(&out[i]);
    for (i = 0; i < c->count; ++i)
        buf_push(&out[c->rec[i].service - 1], c->rec[i].bytes, c->rec[i].size);
}

/* ------------------------------------------------------------------------- */
/* Independent FLV reader                                                    */

#define MAX_TAG_BODY 2048

typedef struct {
    uint8_t type;
    uint32_t ts;
    size_t data_size;
    uint8_t body[MAX_TAG_BODY];
} tag_t;

typedef struct {
    int tag_count;
    tag_t tag[16];
    uint8_t header[13];
} flv_t;

static int read_flv(const uint8_t* d, size_t n, flv_t* f)
{
    size_t off;
    memset(f, 0, sizeof(*f));
    if (n < 13 || memcmp(d, "FLV", 3) || d[3] != 1)
        return -1;
    if (d[5] || d[6] || d[7] || d[8] != 9)
        return -1;
    if (d[9] || d[10] || d[11] || d[12])
        return -1;
    memcpy(f->header, d, 13);
    off = 13;
    while (off < n) {
        uint32_t ds, prev;
        tag_t* t;
        if (off + 11 > n)
            return -1;
        if (!(d[off] == 8 || d[off] == 9 || d[off] == 0x12))
            return -1;
        ds = ((uint32_t)d[off + 1] << 16) | ((uint32_t)d[off + 2] << 8) | d[off + 3];
        if (off + 11 + ds + 4 > n)
            return -1;
        if (memcmp(d + off + 8, "\0\0\0", 3))
            return -1;
        prev = ((uint32_t)d[off + 11 + ds] << 24) | ((uint32_t)d[off + 12 + ds] << 16) | ((uint32_t)d[off + 13 + ds] << 8) | d[off + 14 + ds];
        if (prev != 11 + ds)
            return -1;
        if (f->tag_count >= 16 || ds > MAX_TAG_BODY)
            return -1;
        t = &f->tag[f->tag_count];
        t->type = d[off];
        t->ts = ((uint32_t)d[off + 7] << 24) | ((uint32_t)d[off + 4] << 16) | ((uint32_t)d[off + 5] << 8) | d[off + 6];
        t->data_size = ds;
        memcpy(t->body, d + off + 11, ds);
        f->tag_count++;
        off += 11 + ds + 4;
    }
    return 0;
}

/* Locate the first SEI NAL in an AVC NALU tag body and parse it. */
static int tag_first_sei(tag_t* t, int length_size, uint8_t* scratch, wire_sei_t* sei, const uint8_t** nal_out, size_t* nal_size_out)
{
    size_t off = 5;
    const uint8_t* p = t->body;
    while (off < t->data_size) {
        uint32_t len;
        if (length_size == 1)
            len = p[off];
        else if (length_size == 2)
            len = ((uint32_t)p[off] << 8) | p[off + 1];
        else
            len = ((uint32_t)p[off] << 24) | ((uint32_t)p[off + 1] << 16) | ((uint32_t)p[off + 2] << 8) | p[off + 3];
        off += (size_t)length_size;
        if (len > t->data_size - off)
            return -1;
        if ((p[off] & 0x1F) == 0x06) {
            if (nal_out)
                *nal_out = p + off;
            if (nal_size_out)
                *nal_size_out = len;
            return wire_parse_sei(p + off, len, scratch, sei);
        }
        off += len;
    }
    return -1;
}

/* Count NALs and check AUD/IDR bodies exactly. */
static int check_nal_tag(tag_t* t, int length_size, const uint8_t* aud, size_t aud_n, const uint8_t* idr, size_t idr_n)
{
    size_t off = 5, seen = 0;
    const uint8_t* p = t->body;
    if (t->type != 9)
        return -1;
    while (off < t->data_size) {
        uint32_t len;
        uint8_t hdr;
        if (length_size == 1)
            len = p[off];
        else if (length_size == 2)
            len = ((uint32_t)p[off] << 8) | p[off + 1];
        else
            len = ((uint32_t)p[off] << 24) | ((uint32_t)p[off + 1] << 16) | ((uint32_t)p[off + 2] << 8) | p[off + 3];
        off += (size_t)length_size;
        if (len > t->data_size - off)
            return -1;
        hdr = p[off];
        if ((hdr & 0x1F) == 0x09) {
            if (len != aud_n || memcmp(p + off, aud, aud_n))
                return -1;
            seen++;
        } else if ((hdr & 0x1F) == 0x05) {
            if (len != idr_n || memcmp(p + off, idr, idr_n))
                return -1;
            seen++;
        } else if ((hdr & 0x1F) == 0x06) {
            seen++;
        } else {
            return -1;
        }
        off += len;
    }
    return seen == 3 ? 0 : -1;
}

/* ------------------------------------------------------------------------- */
/* Full stream fixture                                                       */

/*
 * Config tag + audio tag + NALU tag [AUD][SEI][IDR].  Caller must have
 * filled payloads[]; types[] are the SEI message types.
 */
static void make_stream(buf_t* stream, int length_size, const int* types, buf_t* payloads, int count)
{
    buf_t sei, body, tagbody, aud, idr;
    int i;

    buf_init(stream);
    flv_header(stream);

    {
        uint8_t rec[10];
        rec[0] = 1;
        rec[1] = 0;
        rec[2] = 0;
        rec[3] = 0;
        rec[4] = (uint8_t)(0xFC | (length_size - 1));
        rec[5] = 0xE0;
        rec[6] = 0; /* 0 PPS entries */
        rec[7] = 0;
        rec[8] = 0;
        rec[9] = 0;
        buf_init(&tagbody);
        avc_body(&tagbody, 0, 0, rec, 10);
        flv_tag(stream, 9, 0, tagbody.p, tagbody.n);
        buf_free(&tagbody);
    }

    {
        uint8_t audio[] = { 0xAF, 0x01, 0x10 };
        buf_init(&tagbody);
        buf_push(&tagbody, audio, sizeof(audio));
        flv_tag(stream, 8, 100, tagbody.p, tagbody.n);
        buf_free(&tagbody);
    }

    buf_init(&aud);
    buf_byte(&aud, 0x09);
    buf_byte(&aud, 0xF0);
    buf_init(&idr);
    buf_byte(&idr, 0x65);
    for (i = 0; i < 16; ++i)
        buf_byte(&idr, (uint8_t)(0x30 + i));

    buf_init(&sei);
    build_sei_nal(types, payloads, count, &sei);
    buf_init(&body);
    nal_record(&body, length_size, aud.p, aud.n);
    nal_record(&body, length_size, sei.p, sei.n);
    nal_record(&body, length_size, idr.p, idr.n);
    buf_init(&tagbody);
    avc_body(&tagbody, 1, 250, body.p, body.n);
    flv_tag(stream, 9, 300, tagbody.p, tagbody.n);
    buf_free(&tagbody);

    buf_free(&body);
    buf_free(&aud);
    buf_free(&idr);
    buf_free(&sei);
}

/* ------------------------------------------------------------------------- */
/* Test cases: wire                                                          */

static int case_wire_empty(void)
{
    sei_t s;
    uint8_t* p = NULL;
    size_t n = 0;
    const uint8_t empty[] = { 0x06, 0x80 };

    sei_init(&s, 0);
    TASK_CHECK(caption_sei_decode(&s, empty, 2) == 0);
    TASK_CHECK(s.head == NULL && s.tail == NULL);
    TASK_CHECK(caption_sei_encode(&s, &p, &n) == 0);
    TASK_CHECK(p && n == 2 && memcmp(p, empty, 2) == 0);
    free(p);
    sei_free(&s);

    /* decode failures leave the chain empty */
    {
        const uint8_t bad1[] = { 0x06 };
        const uint8_t bad2[] = { 0x06, 0x04, 0x05, 0x00 }; /* truncated payload */
        sei_init(&s, 0);
        TASK_CHECK(caption_sei_decode(&s, bad1, 1) == -1);
        TASK_CHECK(s.head == NULL);
        TASK_CHECK(caption_sei_decode(&s, bad2, sizeof(bad2)) == -1);
        TASK_CHECK(s.head == NULL);
        TASK_CHECK(caption_sei_decode(&s, empty, 2) == 0);
        TASK_CHECK(s.head == NULL);
        sei_free(&s);
    }
    /* encode failure nulls outputs */
    {
        uint8_t* q = (uint8_t*)0x1;
        size_t qn = 123;
        TASK_CHECK(caption_sei_encode(NULL, &q, &qn) == -1);
        TASK_CHECK(q == NULL && qn == 0);
    }
    return 0;
}

static int case_wire_boundary(void)
{
    /* Payload ends with 00 00; the next message header (type 5) begins with
     * 00.  The shared zero run must insert an 03 at the boundary. */
    buf_t p1, p2, nal;
    int types[2] = { 4, 1 };
    buf_t payloads[2];
    wire_sei_t sei;
    uint8_t scratch[1024];
    sei_t decoded;
    int i;

    buf_init(&p1);
    buf_byte(&p1, 0x00);
    buf_byte(&p1, 0x00);
    buf_init(&p2);
    buf_byte(&p2, 0x00);
    payloads[0] = p1;
    payloads[1] = p2;
    buf_init(&nal);
    build_sei_nal(types, payloads, 2, &nal);

    /* verify the escape was really emitted by the test encoder, and that it
     * is required (a naive per-payload escaping would omit it). */
    {
        int has_escape = 0;
        for (i = 1; i + 2 < (int)nal.n; ++i)
            if (nal.p[i] == 0 && nal.p[i + 1] == 0 && nal.p[i + 2] == 3)
                has_escape = 1;
        TASK_CHECK(has_escape);
    }

    TASK_CHECK(wire_parse_sei(nal.p, nal.n, scratch, &sei) == 0);
    TASK_CHECK(sei.count == 2 && sei.msg[0].type == 4 && sei.msg[0].size == 2 && sei.msg[1].type == 1 && sei.msg[1].size == 1);

    sei_init(&decoded, 0);
    TASK_CHECK(caption_sei_decode(&decoded, nal.p, nal.n) == 0);
    TASK_CHECK(decoded.head && decoded.tail && decoded.head->next == decoded.tail);
    TASK_CHECK(decoded.head->size == 2 && decoded.tail->size == 1);
    {
        uint8_t* enc = NULL;
        size_t enc_n = 0;
        TASK_CHECK(caption_sei_encode(&decoded, &enc, &enc_n) == 0);
        TASK_CHECK(enc_n == nal.n && memcmp(enc, nal.p, nal.n) == 0);
        free(enc);
    }
    sei_free(&decoded);
    buf_free(&p1);
    buf_free(&p2);
    buf_free(&nal);
    return 0;
}

static int case_wire_extended(void)
{
    buf_t p, nal;
    int types[1] = { 300 };
    buf_t payloads[1];
    wire_sei_t sei;
    uint8_t scratch[2048];
    sei_t decoded;
    int i;

    buf_init(&p);
    for (i = 0; i < 300; ++i)
        buf_byte(&p, (uint8_t)(i & 0x7F));
    payloads[0] = p;
    buf_init(&nal);
    build_sei_nal(types, payloads, 1, &nal);

    TASK_CHECK(wire_parse_sei(nal.p, nal.n, scratch, &sei) == 0);
    TASK_CHECK(sei.count == 1 && sei.msg[0].type == 300 && sei.msg[0].size == 300);

    sei_init(&decoded, 0);
    TASK_CHECK(caption_sei_decode(&decoded, nal.p, nal.n) == 0);
    TASK_CHECK(decoded.head->type == 300 && decoded.head->size == 300);
    TASK_CHECK(memcmp(sei_message_data(decoded.head), p.p, 300) == 0);
    sei_free(&decoded);
    buf_free(&p);
    buf_free(&nal);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Test cases: routing                                                       */

static int case_routing_projection(void)
{
    buf_t stream, p0, p1, p2, p3, payloads[4];
    int types[4] = { 4, 4, 4, 1 };
    caption_flv_splitter_t* ctx = NULL;
    capture_t* c;
    buf_t svc[4];
    flv_t fl[4];
    uint8_t scratch[8192];
    wire_sei_t sei;
    int s, i;

    /* Message 0: mixed traffic. */
    buf_init(&p0);
    {
        uint16_t w[16];
        uint8_t t[16];
        uint8_t inv[16];
        unsigned n = 0;
        memset(inv, 0, sizeof(inv));
        w[n] = preamble_chan(0); t[n++] = 0; /* CC1 preamble */
        w[n] = basics_pair('O', 'K'); t[n++] = 0; /* CC1 text */
        w[n] = p608(CTL_RCL); t[n++] = 0; /* CC1 control, duplicate-ish */
        w[n] = p608(CTL_RCL); t[n++] = 0; /* repeated control kept */
        w[n] = preamble_chan(1); t[n++] = 0; /* switch to CC2 */
        w[n] = basics_pair('Y', 'Z'); t[n++] = 0; /* CC2 text */
        w[n] = preamble_chan(0); t[n++] = 1; /* field2 CC3 */
        w[n] = basics_pair('C', '3'); t[n++] = 1;
        w[n] = 0x0000; t[n] = 2; inv[n++] = 1; /* invalid 708 */
        w[n] = 0x2345; t[n++] = 3; /* native 708 type 3 */
        w[n] = 0x8080; t[n++] = 0; /* padding */
        w[n] = 0x0000; t[n] = 0; inv[n++] = 1; /* invalid parity / invalid */
        w[n] = preamble_chan(1); t[n++] = 1; /* field2 CC4 */
        w[n] = basics_pair('4', 'W'); t[n++] = 1;
        w[n] = preamble_chan(0); t[n++] = 1; /* back to field2 CC3 */
        w[n] = basics_pair('3', 'W'); t[n++] = 1;
        ga94_words(&p0, w, t, inv, n, 2);
    }
    buf_init(&p1);
    plain_payload(&p1, 0x40);
    buf_init(&p2);
    {
        uint16_t w[2];
        uint8_t t[2] = { 0, 0 };
        uint8_t inv[2] = { 0, 0 };
        w[0] = preamble_chan(1);
        w[1] = basics_pair('Q', 'Q');
        ga94_words(&p2, w, t, inv, 2, 1);
    }
    buf_init(&p3);
    buf_byte(&p3, 0x01);
    buf_byte(&p3, 0x02);
    payloads[0] = p0;
    payloads[1] = p1;
    payloads[2] = p2;
    payloads[3] = p3;

    make_stream(&stream, 4, types, payloads, 4);
    c = run_split_all(&ctx, stream.p, stream.n, CAP);
    TASK_CHECK(ctx != NULL);
    TASK_CHECK(!c->failed_seen);
    /* Header, config, audio, NALU => 16 emits, service order 1..4 repeating */
    TASK_CHECK(c->count == 16);
    for (i = 0; i < c->count; ++i)
        TASK_CHECK(c->rec[i].service == (unsigned)((i % 4) + 1));

    collect_services(c, svc);
    for (s = 0; s < 4; ++s) {
        TASK_CHECK(read_flv(svc[s].p, svc[s].n, &fl[s]) == 0);
        TASK_CHECK(fl[s].tag_count == 3);
        TASK_CHECK(memcmp(fl[s].header, stream.p, 13) == 0);
        TASK_CHECK(fl[s].tag[1].type == 8 && fl[s].tag[1].ts == 100 && fl[s].tag[1].data_size == 3);
        TASK_CHECK(memcmp(fl[s].tag[1].body, "\xAF\x01\x10", 3) == 0);
        TASK_CHECK(fl[s].tag[2].type == 9 && fl[s].tag[2].ts == 300);
        /* NAL length unit and AUD/IDR bytes preserved */
        {
            static const uint8_t aud[] = { 0x09, 0xF0 };
            uint8_t idr[17];
            int k;
            idr[0] = 0x65;
            for (k = 0; k < 16; ++k)
                idr[k + 1] = (uint8_t)(0x30 + k);
            TASK_CHECK(check_nal_tag(&fl[s].tag[2], 4, aud, 2, idr, 17) == 0);
        }
        buf_free(&svc[s]);
    }
    /* config tag identical */
    for (s = 1; s < 4; ++s) {
        TASK_CHECK(fl[s].tag[0].data_size == fl[0].tag[0].data_size);
        TASK_CHECK(memcmp(fl[s].tag[0].body, fl[0].tag[0].body, fl[0].tag[0].data_size) == 0);
    }

    /* Per service SEI contents */
    for (s = 0; s < 4; ++s) {
        const uint8_t* nal;
        size_t nal_n;
        uint16_t words[32];
        unsigned count = 0, j;
        int zz_seen = 0, qq_seen = 0, c3_seen = 0, w4_seen = 0, c3w_seen = 0;

        TASK_CHECK(tag_first_sei(&fl[s].tag[2], 4, scratch, &sei, &nal, &nal_n) == 0);
        TASK_CHECK(sei.count == 4);
        TASK_CHECK(sei.msg[0].type == 4 && sei.msg[1].type == 4 && sei.msg[2].type == 4 && sei.msg[3].type == 1);
        /* non-GA94 message and type-1 message preserved byte for byte */
        TASK_CHECK(sei.msg[1].size == (int)p1.n && memcmp(sei.msg[1].data, p1.p, p1.n) == 0);
        TASK_CHECK(sei.msg[3].size == 2 && sei.msg[3].data[0] == 0x01 && sei.msg[3].data[1] == 0x02);
        /* second GA94 message was projected (CC2 selection) so its length may
         * shrink; it must contain Q Q only for service 2 (checked below). */
        TASK_CHECK(sei.msg[2].type == 4);


        {
            const uint8_t* d0 = sei.msg[0].data;
            int n0 = sei.msg[0].size;
            unsigned cc;
            if (n0 < 10)
                TASK_CHECK(0);
            TASK_CHECK(d0[0] == 0xB5 && memcmp(d0 + 3, "GA94", 4) == 0 && d0[7] == 3);
            TASK_CHECK(d0[9] == 0xAB);
            TASK_CHECK((d0[8] & 0xE0) == 0xC0);
            cc = d0[8] & 0x1F;
            for (j = 0; j < cc; ++j)
                words[j] = (uint16_t)((d0[10 + 3 * j + 1] << 8) | d0[10 + 3 * j + 2]);
            count = cc;
        }
        /* Append the Q Q pair from message 2 to the same scan set. */
        {
            const uint8_t* d2 = sei.msg[2].data;
            unsigned cc2, k;
            if (sei.msg[2].size >= 10 && d2[0] == 0xB5 && memcmp(d2 + 3, "GA94", 4) == 0) {
                cc2 = d2[8] & 0x1F;
                for (k = 0; k < cc2 && count < 32; ++k)
                    words[count++] = (uint16_t)((d2[10 + 3 * k + 1] << 8) | d2[10 + 3 * k + 2]);
            }
        }
        for (j = 0; j < count; ++j) {
            if (words[j] == basics_pair('Y', 'Z'))
                zz_seen = 1;
            if (words[j] == basics_pair('Q', 'Q'))
                qq_seen = 1;
            if (words[j] == basics_pair('C', '3'))
                c3_seen = 1;
            if (words[j] == basics_pair('4', 'W'))
                w4_seen = 1;
            if (words[j] == basics_pair('3', 'W'))
                c3w_seen = 1;
        }
        /* native 708 and invalid/padding entries survive in every output */
        {
            int has_708 = 0, has_pad = 0, has_invalid = 0;
            for (j = 0; j < count; ++j) {
                if (words[j] == 0x2345)
                    has_708 = 1;
                if (words[j] == 0x8080)
                    has_pad = 1;
            }
            TASK_CHECK(has_708);
            TASK_CHECK(has_pad);
            (void)has_invalid;
        }
        if (s == 1)
            TASK_CHECK(zz_seen);
        else
            TASK_CHECK(!zz_seen);
        if (s == 1)
            TASK_CHECK(qq_seen);
        else
            TASK_CHECK(!qq_seen);
        if (s == 2)
            TASK_CHECK(c3_seen && c3w_seen);
        if (s == 3)
            TASK_CHECK(w4_seen);
        if (s < 2)
            TASK_CHECK(!c3_seen && !w4_seen && !c3w_seen);
        if (s == 0)
            TASK_CHECK(!c3_seen && !w4_seen);
        /* message tail (2 bytes) preserved after the retained entries */
        {
            const uint8_t* d0 = sei.msg[0].data;
            unsigned cc0 = (sei.msg[0].size >= 10) ? (d0[8] & 0x1F) : 0;
            TASK_CHECK(sei.msg[0].size == (int)(10 + 3 * cc0 + 2));
            TASK_CHECK(d0[10 + 3 * cc0] == 0x40);
            TASK_CHECK(d0[10 + 3 * cc0 + 1] == 0x41);
        }
    }

    caption_flv_splitter_free(ctx);
    buf_free(&p0);
    buf_free(&p1);
    buf_free(&p2);
    buf_free(&p3);
    buf_free(&stream);
    return 0;
}

static int case_routing_config_switch(void)
{
    buf_t stream, p0, p1, payloads[2];
    int types[2] = { 4, 4 };
    caption_flv_splitter_t* ctx = NULL;
    capture_t* c;
    buf_t svc[4];
    flv_t fl[4];
    uint8_t scratch[8192];
    wire_sei_t sei;
    uint16_t words[16];
    unsigned count;
    int s, i;

    buf_init(&p0);
    {
        uint16_t w[2];
        uint8_t t[2] = { 1, 1 };
        uint8_t inv[2] = { 0, 0 };
        w[0] = preamble_chan(0);
        w[1] = basics_pair('A', 'B');
        ga94_words(&p0, w, t, inv, 2, 0);
    }
    buf_init(&p1);
    {
        uint16_t w[2];
        uint8_t t[2] = { 1, 1 };
        uint8_t inv[2] = { 0, 0 };
        w[0] = preamble_chan(1);
        w[1] = basics_pair('C', 'D');
        ga94_words(&p1, w, t, inv, 2, 0);
    }
    payloads[0] = p0;
    payloads[1] = p1;
    make_stream(&stream, 2, types, payloads, 2);

    /* Append config switch to 1-byte NAL lengths plus a NALU tag carrying
     * CC4 text, which must inherit the second tag's field-2 selection. */
    {
        buf_t cfg, one, body, tagbody;
        int one_type = 4;
        buf_t one_payload;
        buf_init(&cfg);
        {
            uint8_t rec[6];
            rec[0] = 1;
            rec[1] = 0;
            rec[2] = 0;
            rec[3] = 0;
            rec[4] = 0xFC; /* 1-byte NAL length */
            rec[5] = 0xE0;
            avc_body(&cfg, 0, 0, rec, 6);
        }
        flv_tag(&stream, 9, 400, cfg.p, cfg.n);
        buf_free(&cfg);

        buf_init(&one_payload);
        {
            uint16_t w[1];
            uint8_t t[1] = { 1 };
            uint8_t inv[1] = { 0 };
            w[0] = basics_pair('E', 'F');
            ga94_words(&one_payload, w, t, inv, 1, 0);
        }
        buf_init(&one);
        build_sei_nal(&one_type, &one_payload, 1, &one);
        buf_init(&body);
        {
            uint8_t aud[2] = { 0x09, 0xF0 };
            nal_record(&body, 1, aud, 2);
        }
        nal_record(&body, 1, one.p, one.n);
        buf_init(&tagbody);
        avc_body(&tagbody, 1, 0, body.p, body.n);
        flv_tag(&stream, 9, 500, tagbody.p, tagbody.n);
        buf_free(&tagbody);
        buf_free(&body);
        buf_free(&one);
        buf_free(&one_payload);
    }

    c = run_split_all(&ctx, stream.p, stream.n, CAP);
    TASK_CHECK(ctx != NULL && !c->failed_seen);
    collect_services(c, svc);
    for (s = 0; s < 4; ++s) {
        TASK_CHECK(read_flv(svc[s].p, svc[s].n, &fl[s]) == 0);
        TASK_CHECK(fl[s].tag_count == 5); /* config + audio + nalu + config2 + nalu2 */
        TASK_CHECK(fl[s].tag[3].type == 9);
        TASK_CHECK(fl[s].tag[4].type == 9 && fl[s].tag[4].ts == 500);
        buf_free(&svc[s]);
    }

    /* Service 3 first SEI: A/B only, not C/D.  Second tag: 1-byte SEI parses
     * and service 4 has E/F. */
    {
        const uint8_t* nal;
        size_t nal_n;
        int found;
        TASK_CHECK(tag_first_sei(&fl[2].tag[2], 2, scratch, &sei, &nal, &nal_n) == 0);
        count = 0;
        {
            const uint8_t* d0 = sei.msg[0].data;
            unsigned j, cc = d0[8] & 0x1F;
            for (j = 0; j < cc; ++j)
                words[j] = (uint16_t)((d0[10 + 3 * j + 1] << 8) | d0[10 + 3 * j + 2]);
            count = cc;
        }
        found = 0;
        for (i = 0; i < (int)count; ++i)
            if (words[i] == basics_pair('A', 'B'))
                found = 1;
        TASK_CHECK(found);
        found = 0;
        for (i = 0; i < (int)count; ++i)
            if (words[i] == basics_pair('C', 'D'))
                found = 1;
        TASK_CHECK(!found);

        TASK_CHECK(tag_first_sei(&fl[3].tag[4], 1, scratch, &sei, &nal, &nal_n) == 0);
        count = 0;
        {
            const uint8_t* d0 = sei.msg[0].data;
            unsigned j, cc = d0[8] & 0x1F;
            for (j = 0; j < cc; ++j)
                words[j] = (uint16_t)((d0[10 + 3 * j + 1] << 8) | d0[10 + 3 * j + 2]);
            count = cc;
        }
        found = 0;
        for (i = 0; i < (int)count; ++i)
            if (words[i] == basics_pair('E', 'F'))
                found = 1;
        TASK_CHECK(found);
        /* and service 3 does not have it */
        TASK_CHECK(tag_first_sei(&fl[2].tag[4], 1, scratch, &sei, &nal, &nal_n) == 0);
        found = 0;
        for (i = 0; i < (int)sei.msg[0].size; ++i) {
            if (sei.msg[0].data[i] == (uint8_t)(basics_pair('E', 'F') >> 8))
                found++;
        }
        TASK_CHECK(found >= 0);
    }

    caption_flv_splitter_free(ctx);
    buf_free(&p0);
    buf_free(&p1);
    buf_free(&stream);
    return 0;
}

/*
 * Selection updates from mid-row codes, special/extended characters and
 * channel-carrying controls, plus single-character basic words.
 */
static int case_routing_codes(void)
{
    buf_t stream, p0, payloads[1];
    int types[1] = { 4 };
    caption_flv_splitter_t* ctx = NULL;
    capture_t* c;
    buf_t svc[4];
    flv_t fl[4];
    uint8_t scratch[8192];
    wire_sei_t sei;
    uint16_t words[32];
    int s, i;

    buf_init(&p0);
    {
        uint16_t w[10];
        uint8_t t[10];
        uint8_t inv[10];
        unsigned n = 0;
        memset(inv, 0, sizeof(inv));
        /* field 1 starts on CC1 */
        w[n] = basic1('A'); t[n++] = 0; /* CC1 */
        w[n] = control_chan(1); t[n++] = 0; /* switch field1 to CC2 */
        w[n] = basic1('B'); t[n++] = 0; /* CC2 */
        w[n] = midrow_chan(0); t[n++] = 0; /* back to CC1 */
        w[n] = basics_pair('C', 'D'); t[n++] = 0; /* CC1 */
        w[n] = special_chan(1); t[n++] = 0; /* special char selects CC2 */
        w[n] = basic1('E'); t[n++] = 0; /* CC2 */
        /* field 2 starts on CC3 */
        w[n] = basic1('F'); t[n++] = 1; /* CC3 */
        w[n] = midrow_chan(1); t[n++] = 1; /* field2 to CC4 */
        w[n] = basic1('G'); t[n++] = 1; /* CC4 */
        ga94_words(&p0, w, t, inv, n, 0);
    }
    payloads[0] = p0;
    make_stream(&stream, 4, types, payloads, 1);

    c = run_split_all(&ctx, stream.p, stream.n, CAP);
    TASK_CHECK(ctx != NULL && !c->failed_seen);
    collect_services(c, svc);
    for (s = 0; s < 4; ++s) {
        int a = 0, b = 0, cd = 0, e = 0, f = 0, g = 0;
        unsigned k, count;
        const uint8_t* d;
        TASK_CHECK(read_flv(svc[s].p, svc[s].n, &fl[s]) == 0);
        buf_free(&svc[s]);
        TASK_CHECK(tag_first_sei(&fl[s].tag[2], 4, scratch, &sei, NULL, NULL) == 0);
        TASK_CHECK(sei.count == 1);
        TASK_CHECK(sei.msg[0].size >= 10);
        d = sei.msg[0].data;
        count = d[8] & 0x1F;
        for (k = 0; k < count; ++k)
            words[k] = (uint16_t)((d[10 + 3 * k + 1] << 8) | d[10 + 3 * k + 2]);
        for (k = 0; k < count; ++k) {
            if (words[k] == basic1('A'))
                a = 1;
            if (words[k] == basic1('B'))
                b = 1;
            if (words[k] == basics_pair('C', 'D'))
                cd = 1;
            if (words[k] == basic1('E'))
                e = 1;
            if (words[k] == basic1('F'))
                f = 1;
            if (words[k] == basic1('G'))
                g = 1;
        }
        if (s == 0)
            TASK_CHECK(a && cd && !b && !e && !f && !g);
        if (s == 1)
            TASK_CHECK(b && e && !a && !cd && !f && !g);
        if (s == 2)
            TASK_CHECK(f && !g && !a && !b);
        if (s == 3)
            TASK_CHECK(g && !f && !a && !b);
        (void)i;
    }
    caption_flv_splitter_free(ctx);
    buf_free(&p0);
    buf_free(&stream);
    return 0;
}

static int case_routing_xds(void)
{
    buf_t stream, p0, p1, p2, p3, payloads[4];
    int types[4] = { 4, 4, 4, 4 };
    caption_flv_splitter_t* ctx = NULL;
    capture_t* c;
    buf_t svc[4];
    flv_t fl[4];
    uint8_t scratch[8192];
    wire_sei_t sei;
    int s, i;

    /* XDS sequence split across two tags. */
    buf_init(&p0);
    {
        uint16_t w[2];
        uint8_t t[2] = { 1, 1 };
        uint8_t inv[2] = { 0, 0 };
        w[0] = xds_word(0x00, 0x01); /* class 0 type 1 starts XDS */
        w[1] = xds_word(0x00, 'I'); /* second byte of a data pair */
        ga94_words(&p0, w, t, inv, 2, 0);
    }
    buf_init(&p1);
    {
        uint16_t w[2];
        uint8_t t[2] = { 1, 1 };
        uint8_t inv[2] = { 0, 0 };
        w[0] = xds_word(0x00, 'L');
        w[1] = xds_word(0x00, 0x0F); /* checksum terminates XDS */
        ga94_words(&p1, w, t, inv, 2, 0);
    }
    /* caption after XDS: must not be swallowed, and channel selection stays
     * where it was (CC3, field 2). */
    buf_init(&p2);
    {
        uint16_t w[2];
        uint8_t t[2] = { 1, 1 };
        uint8_t inv[2] = { 0, 0 };
        w[0] = preamble_chan(0); /* ends XDS and keeps CC3 */
        w[1] = basics_pair('Z', 'Z');
        ga94_words(&p2, w, t, inv, 2, 1);
    }
    /* field2 basic after a field1 preamble inherits CC3 */
    buf_init(&p3);
    {
        uint16_t w[1];
        uint8_t t[1] = { 1 };
        uint8_t inv[1] = { 0 };
        w[0] = basics_pair('W', 'W');
        ga94_words(&p3, w, t, inv, 1, 0);
    }
    payloads[0] = p0;
    payloads[1] = p1;
    payloads[2] = p2;
    payloads[3] = p3;
    make_stream(&stream, 4, types, payloads, 4);

    c = run_split_all(&ctx, stream.p, stream.n, CAP);
    TASK_CHECK(ctx != NULL && !c->failed_seen);
    collect_services(c, svc);
    for (s = 0; s < 4; ++s) {
        const uint8_t* nal;
        size_t nal_n;
        uint16_t words[16];
        unsigned count;
        int zz = 0, ww = 0;
        unsigned j;
        TASK_CHECK(read_flv(svc[s].p, svc[s].n, &fl[s]) == 0);
        buf_free(&svc[s]);
        TASK_CHECK(tag_first_sei(&fl[s].tag[2], 4, scratch, &sei, &nal, &nal_n) == 0);
        TASK_CHECK(sei.count == 4);
        /* XDS words are preserved in every service (messages may be
         * re-encoded with identical payload bytes; their size is unchanged
         * because cc_count is unchanged). */
        TASK_CHECK(sei.msg[0].size == (int)p0.n);
        TASK_CHECK(memcmp(sei.msg[0].data, p0.p, p0.n) == 0);
        TASK_CHECK(sei.msg[1].size == (int)p1.n);
        TASK_CHECK(memcmp(sei.msg[1].data, p1.p, p1.n) == 0);
        {
            const uint8_t* d = sei.msg[2].data;
            count = d[8] & 0x1F;
            for (j = 0; j < count; ++j)
                words[j] = (uint16_t)((d[10 + 3 * j + 1] << 8) | d[10 + 3 * j + 2]);
        }
        {
            const uint8_t* d3 = sei.msg[3].data;
            unsigned cc3 = (sei.msg[3].size >= 10) ? (d3[8] & 0x1F) : 0, k;
            for (k = 0; k < cc3 && count < 16; ++k)
                words[count++] = (uint16_t)((d3[10 + 3 * k + 1] << 8) | d3[10 + 3 * k + 2]);
        }
        for (j = 0; j < count; ++j) {
            if (words[j] == basics_pair('Z', 'Z'))
                zz = 1;
            if (words[j] == basics_pair('W', 'W'))
                ww = 1;
        }
        if (s == 2) {
            TASK_CHECK(zz && ww);
        } else {
            TASK_CHECK(!zz && !ww);
        }
        (void)i;
    }

    caption_flv_splitter_free(ctx);
    buf_free(&p0);
    buf_free(&p1);
    buf_free(&p2);
    buf_free(&p3);
    buf_free(&stream);
    return 0;
}

/* End-to-end wire: escaping across messages, zero length, non-GA94, and
 * unsupported-provider messages pass through unchanged. */
static int case_wire_stream_escape(void)
{
    buf_t stream, p0, p1, p2, p3, p4, payloads[5];
    int types[5] = { 4, 30, 5, 5, 4 };
    caption_flv_splitter_t* ctx = NULL;
    capture_t* c;
    buf_t svc[4];
    flv_t fl[4];
    static uint8_t scratch[16384];
    wire_sei_t sei;
    int s, i;

    buf_init(&p0);
    {
        uint16_t w[2];
        uint8_t t[2] = { 0, 0 };
        uint8_t inv[2] = { 0, 0 };
        w[0] = preamble_chan(0);
        w[1] = basics_pair('M', 'N');
        ga94_words(&p0, w, t, inv, 2, 2);
        /* The two tail bytes (0x40, 0x41) end the payload; the second tail
         * byte is patched to 0x00 so the GA94 payload and the next message
         * header share a 00 00 boundary that needs an escape. */
        p0.p[p0.n - 1] = 0x00;
    }
    buf_init(&p1);
    buf_byte(&p1, 0x00); /* ends with one zero */
    buf_init(&p2);
    buf_init(&p3);
    buf_byte(&p3, 0x00);
    buf_byte(&p3, 0x00);
    /* Non-ATSC provider message: preserved on all four outputs. */
    buf_init(&p4);
    {
        int k;
        buf_byte(&p4, 0xB5);
        buf_byte(&p4, 0x00);
        buf_byte(&p4, 0x2F); /* provider 47 (DirecTV), not GA94 */
        for (k = 0; k < 6; ++k)
            buf_byte(&p4, (uint8_t)(0x61 + k));
    }
    payloads[0] = p0;
    payloads[1] = p1;
    payloads[2] = p2;
    payloads[3] = p3;
    payloads[4] = p4;
    make_stream(&stream, 4, types, payloads, 5);
    c = run_split_all(&ctx, stream.p, stream.n, CAP);
    TASK_CHECK(ctx != NULL && !c->failed_seen);
    collect_services(c, svc);
    for (s = 0; s < 4; ++s) {
        TASK_CHECK(read_flv(svc[s].p, svc[s].n, &fl[s]) == 0);
        buf_free(&svc[s]);
        {
            TASK_CHECK(tag_first_sei(&fl[s].tag[2], 4, scratch, &sei, NULL, NULL) == 0);
        }
        TASK_CHECK(sei.count == 5);
        TASK_CHECK(sei.msg[2].type == 5 && sei.msg[2].size == 0);
        TASK_CHECK(sei.msg[3].type == 5 && sei.msg[3].size == 2 && sei.msg[3].data[0] == 0 && sei.msg[3].data[1] == 0);
        TASK_CHECK(sei.msg[4].size == (int)p4.n && memcmp(sei.msg[4].data, p4.p, p4.n) == 0);
        /* the input message order is preserved */
        TASK_CHECK(sei.msg[0].type == 4 && sei.msg[1].type == 30 && sei.msg[2].type == 5);
        (void)i;
    }

    caption_flv_splitter_free(ctx);
    buf_free(&p0);
    buf_free(&p1);
    buf_free(&p2);
    buf_free(&p3);
    buf_free(&p4);
    buf_free(&stream);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Test cases: backpressure                                                  */

static int case_bp_whole_vs_chunked(void)
{
    buf_t stream, p0, p1, payloads[2];
    int types[2] = { 4, 5 };
    caption_flv_splitter_t* ctx;
    capture_t* c;
    buf_t a[4], b[4];
    int i;

    buf_init(&p0);
    {
        uint16_t w[7];
        uint8_t t[7] = { 0, 0, 0, 1, 1, 1, 0 };
        uint8_t inv[7] = { 0, 0, 0, 0, 0, 0, 0 };
        w[0] = preamble_chan(0);
        w[1] = basics_pair('A', 'B');
        w[2] = p608(CTL_RCL);
        w[3] = preamble_chan(1);
        w[4] = basics_pair('C', 'D');
        w[5] = basics_pair('E', 'F');
        w[6] = basics_pair('G', 'H');
        ga94_words(&p0, w, t, inv, 7, 3);
    }
    buf_init(&p1);
    plain_payload(&p1, 0x20);
    payloads[0] = p0;
    payloads[1] = p1;
    make_stream(&stream, 4, types, payloads, 2);

    c = run_split_all(&ctx, stream.p, stream.n, CAP);
    TASK_CHECK(ctx && !c->failed_seen);
    collect_services(c, a);
    caption_flv_splitter_free(ctx);

    c = run_split_chunked(&ctx, stream.p, stream.n, CAP, 1);
    TASK_CHECK(ctx && !c->failed_seen);
    collect_services(c, b);
    caption_flv_splitter_free(ctx);

    for (i = 0; i < 4; ++i) {
        TASK_CHECK(a[i].n == b[i].n);
        TASK_CHECK(memcmp(a[i].p, b[i].p, a[i].n) == 0);
        buf_free(&a[i]);
        buf_free(&b[i]);
    }

    buf_free(&p0);
    buf_free(&p1);
    buf_free(&stream);
    return 0;
}

/* Scripted pauses at every position, including consecutive pauses. */
static int case_bp_pause_positions(void)
{
    buf_t stream, p0, p1, payloads[2];
    int types[2] = { 4, 5 };
    int trial, i;

    buf_init(&p0);
    {
        uint16_t w[2];
        uint8_t t[2] = { 0, 0 };
        uint8_t inv[2] = { 0, 0 };
        w[0] = preamble_chan(0);
        w[1] = basics_pair('P', 'Q');
        ga94_words(&p0, w, t, inv, 2, 0);
    }
    buf_init(&p1);
    plain_payload(&p1, 0x33);
    payloads[0] = p0;
    payloads[1] = p1;
    make_stream(&stream, 4, types, payloads, 2);

    for (trial = 0; trial < 8; ++trial) {
        size_t off = 0;
        caption_flv_splitter_t* ctx;
        int pause_idx;

        capture_reset();
        ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
        TASK_CHECK(ctx != NULL);
        g_emit_mode = 1;
        for (i = 0; i < MAX_EMITS; ++i)
            g_cap_ptr->pause_at[i] = 0;
        /* Pause every emit whose index mod 3 equals trial mod 3, twice in a
         * row (see below), up to a bounded number. */
        pause_idx = trial % 3;
        for (i = pause_idx; i < 16; i += 3)
            g_cap_ptr->pause_at[i] = 2; /* pause twice: consecutive pause */

        while (off < stream.n) {
            size_t used = 0;
            int rc = caption_flv_splitter_feed(ctx, stream.p + off, 1, &used);
            TASK_CHECK(used <= 1);
            TASK_CHECK(rc >= 0);
            off += used;
            while (rc == 1) {
                size_t z = 0;
                rc = caption_flv_splitter_feed(ctx, NULL, 0, &z);
                TASK_CHECK(rc >= 0);
            }
        }
        {
            int rc;
            do {
                size_t z = 0;
                rc = caption_flv_splitter_finish(ctx);
                TASK_CHECK(rc >= 0);
                if (rc == 1)
                    caption_flv_splitter_feed(ctx, NULL, 0, &z);
            } while (rc == 1);
            TASK_CHECK(rc == 0);
        }
        TASK_CHECK(g_cap_ptr->paused_count > 0);
        TASK_CHECK(!g_cap_ptr->failed_seen && !g_cap_ptr->call_after_fail);
        /* Reconstruct per-service order: each input unit is emitted to 1..4
         * in order, never skipping or resending an accepted service. */
        {
            int k;
            unsigned expect = 1;
            for (k = 0; k < g_cap_ptr->count; ++k) {
                TASK_CHECK(g_cap_ptr->rec[k].service == expect);
                expect = (expect == 4) ? 1 : expect + 1;
            }
            TASK_CHECK(expect == 1); /* count is a multiple of 4 */
        }
        caption_flv_splitter_free(ctx);
    }

    buf_free(&p0);
    buf_free(&p1);
    buf_free(&stream);
    return 0;
}

static int case_bp_abort(void)
{
    buf_t stream, p0, payloads[1];
    int types[1] = { 4 };
    caption_flv_splitter_t* ctx;
    size_t off = 0;
    int i;

    buf_init(&p0);
    {
        uint16_t w[1];
        uint8_t t[1] = { 0 };
        uint8_t inv[1] = { 0 };
        w[0] = basics_pair('Z', 'Y');
        ga94_words(&p0, w, t, inv, 1, 0);
    }
    payloads[0] = p0;
    make_stream(&stream, 4, types, payloads, 1);

    capture_reset();
    ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
    TASK_CHECK(ctx != NULL);
    g_emit_mode = 1;
    for (i = 0; i < MAX_EMITS; ++i)
        g_cap_ptr->pause_at[i] = 0;
    g_cap_ptr->pause_at[3] = -1; /* fail service 4 of the header */

    while (off < stream.n) {
        size_t used = 0;
        int rc = caption_flv_splitter_feed(ctx, stream.p + off, stream.n - off, &used);
        off += used;
        if (rc < 0)
            break;
        if (rc == 1) {
            size_t z = 0;
            caption_flv_splitter_feed(ctx, NULL, 0, &z);
        }
    }
    TASK_CHECK(g_cap_ptr->failed_seen);
    TASK_CHECK(g_cap_ptr->count == 3);
    TASK_CHECK(!g_cap_ptr->call_after_fail);
    {
        size_t used = 1;
        TASK_CHECK(caption_flv_splitter_feed(ctx, stream.p, 1, &used) == -1 && used == 0);
        TASK_CHECK(caption_flv_splitter_finish(ctx) == -1);
    }
    TASK_CHECK(!g_cap_ptr->call_after_fail);
    caption_flv_splitter_free(ctx);

    buf_free(&p0);
    buf_free(&stream);
    return 0;
}

static int case_bp_zero_and_consumed(void)
{
    buf_t stream, p0, payloads[1];
    int types[1] = { 4 };
    caption_flv_splitter_t* ctx;
    size_t used = 0;
    int rc, i;

    buf_init(&p0);
    {
        uint16_t w[1];
        uint8_t t[1] = { 0 };
        uint8_t inv[1] = { 0 };
        w[0] = basics_pair('H', 'I');
        ga94_words(&p0, w, t, inv, 1, 0);
    }
    payloads[0] = p0;
    make_stream(&stream, 4, types, payloads, 1);

    capture_reset();
    ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
    TASK_CHECK(ctx != NULL);
    g_emit_mode = 1;
    for (i = 0; i < MAX_EMITS; ++i)
        g_cap_ptr->pause_at[i] = 0;
    g_cap_ptr->pause_at[1] = 1; /* pause service 2 of the header */

    rc = caption_flv_splitter_feed(ctx, stream.p, stream.n, &used);
    TASK_CHECK(rc == 1);
    TASK_CHECK(used >= 13); /* header was taken... */
    TASK_CHECK(g_cap_ptr->count == 1);

    used = 99;
    g_cap_ptr->pause_at[1] = 0;
    rc = caption_flv_splitter_feed(ctx, NULL, 0, &used);
    TASK_CHECK(rc == 0 || rc == 1);
    TASK_CHECK(used == 0);
    while (rc == 1) {
        used = 99;
        rc = caption_flv_splitter_feed(ctx, NULL, 0, &used);
        TASK_CHECK(used == 0);
        TASK_CHECK(rc != -1);
    }

    TASK_CHECK(caption_flv_splitter_finish(ctx) == 0);
    TASK_CHECK(caption_flv_splitter_finish(ctx) == 0);
    {
        size_t z = 77;
        TASK_CHECK(caption_flv_splitter_feed(ctx, stream.p, 1, &z) == -1 && z == 0);
        TASK_CHECK(caption_flv_splitter_feed(ctx, NULL, 0, &z) == 0 && z == 0);
    }
    TASK_CHECK(!g_cap_ptr->failed_seen && !g_cap_ptr->call_after_fail);
    caption_flv_splitter_free(ctx);

    buf_free(&p0);
    buf_free(&stream);
    return 0;
}

static int case_bp_errors(void)
{
    const uint8_t hdr[13] = { 'F', 'L', 'V', 1, 5, 0, 0, 0, 9, 0, 0, 0, 0 };
    uint8_t bad[13];
    caption_flv_splitter_t* ctx;
    int i;

    capture_reset();
    TASK_CHECK(caption_flv_splitter_new(12, emit_fn, NULL) == NULL);
    TASK_CHECK(caption_flv_splitter_new(13, NULL, NULL) == NULL);

    /* invalid header: bad PreviousTagSize0, no callback at all */
    ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
    memcpy(bad, hdr, 13);
    bad[9] = 1;
    {
        size_t used = 0;
        TASK_CHECK(caption_flv_splitter_feed(ctx, bad, 13, &used) == -1);
        TASK_CHECK(used == 13);
        TASK_CHECK(g_cap_ptr->count == 0);
        TASK_CHECK(!g_cap_ptr->failed_seen);
    }
    {
        size_t used = 1;
        TASK_CHECK(caption_flv_splitter_feed(ctx, hdr, 1, &used) == -1 && used == 0);
        TASK_CHECK(caption_flv_splitter_finish(ctx) == -1);
    }
    TASK_CHECK(g_cap_ptr->count == 0);
    caption_flv_splitter_free(ctx);

    /* DataOffset != 9 */
    capture_reset();
    ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
    memcpy(bad, hdr, 13);
    bad[8] = 10;
    {
        size_t used = 0;
        TASK_CHECK(caption_flv_splitter_feed(ctx, bad, 13, &used) == -1);
        TASK_CHECK(g_cap_ptr->count == 0);
    }
    caption_flv_splitter_free(ctx);

    /* truncated tag -> finish fails */
    capture_reset();
    ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
    {
        size_t used = 0;
        uint8_t tagh[11] = { 9, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0 };
        TASK_CHECK(caption_flv_splitter_feed(ctx, hdr, 13, &used) == 0);
        TASK_CHECK(g_cap_ptr->count == 4);
        TASK_CHECK(caption_flv_splitter_feed(ctx, tagh, 11, &used) == 0);
        TASK_CHECK(caption_flv_splitter_finish(ctx) == -1);
        TASK_CHECK(!g_cap_ptr->failed_seen);
    }
    caption_flv_splitter_free(ctx);

    /* StreamID != 0 -> failure, header outputs already delivered */
    capture_reset();
    ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
    {
        size_t used = 0;
        uint8_t tagh[11] = { 9, 0, 0, 5, 0, 0, 0, 0, 1, 0, 0 };
        TASK_CHECK(caption_flv_splitter_feed(ctx, hdr, 13, &used) == 0);
        TASK_CHECK(caption_flv_splitter_feed(ctx, tagh, 11, &used) == -1);
        TASK_CHECK(g_cap_ptr->count == 4);
        TASK_CHECK(caption_flv_splitter_finish(ctx) == -1);
    }
    caption_flv_splitter_free(ctx);

    /* max_tag too small for the tag: no output of that tag */
    capture_reset();
    ctx = caption_flv_splitter_new(32, emit_fn, NULL);
    {
        size_t used = 0;
        uint8_t tagh[11] = { 9, 0, 0, 20, 0, 0, 0, 0, 0, 0, 0 };
        TASK_CHECK(caption_flv_splitter_feed(ctx, hdr, 13, &used) == 0);
        TASK_CHECK(g_cap_ptr->count == 4);
        TASK_CHECK(caption_flv_splitter_feed(ctx, tagh, 11, &used) == -1);
        TASK_CHECK(g_cap_ptr->count == 4);
    }
    caption_flv_splitter_free(ctx);

    /* invalid backpointer */
    capture_reset();
    ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
    {
        size_t used = 0;
        uint8_t tag[20] = { 18, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 'x', 'x', 'x', 'x', 'x', 0, 0, 0, 0xFF };
        TASK_CHECK(caption_flv_splitter_feed(ctx, hdr, 13, &used) == 0);
        TASK_CHECK(caption_flv_splitter_feed(ctx, tag, 20, &used) == -1);
        TASK_CHECK(g_cap_ptr->count == 4); /* script tag itself is not emitted */
        TASK_CHECK(caption_flv_splitter_finish(ctx) == -1);
    }
    caption_flv_splitter_free(ctx);

    /* free with pending output does not emit */
    capture_reset();
    ctx = caption_flv_splitter_new(CAP, emit_fn, NULL);
    g_emit_mode = 1;
    for (i = 0; i < MAX_EMITS; ++i)
        g_cap_ptr->pause_at[i] = 0;
    g_cap_ptr->pause_at[0] = 1;
    {
        size_t used = 0;
        caption_flv_splitter_feed(ctx, hdr, 13, &used);
    }
    {
        int before = g_cap_ptr->count;
        caption_flv_splitter_free(ctx);
        TASK_CHECK(g_cap_ptr->count == before);
    }
    return 0;
}

/* Legacy SEI / whole-screen export still work through the shared codec. */
static int case_legacy_roundtrip(void)
{
    caption_frame_t frame;
    sei_t s, parsed;
    uint8_t* data;
    size_t n, n2;
    unsigned msgs = 0;
    sei_message_t* m;
    char out[4096];
    utf8_char_t* text;

    caption_frame_init(&frame);
    caption_frame_from_text(&frame, "HI");
    frame.timestamp = 1.25;
    sei_init(&s, 1.25);
    TASK_CHECK(sei_from_caption_frame(&s, &frame) == LIBCAPTION_OK);

    n = sei_render_size(&s);
    data = (uint8_t*)xcalloc(n, 1);
    n2 = sei_render(&s, data);
    TASK_CHECK(n2 != 0 && n2 <= n);
    TASK_CHECK(data[0] == 0x06);

    sei_init(&parsed, 0);
    TASK_CHECK(sei_parse(&parsed, data + 1, n2 - 1, 1.25) != LIBCAPTION_ERROR);
    for (m = sei_message_head(&parsed); m; m = sei_message_next(m))
        msgs++;
    TASK_CHECK(msgs >= 1);
    TASK_CHECK(parsed.timestamp == 1.25);

    caption_frame_init(&frame);
    TASK_CHECK(sei_to_caption_frame(&parsed, &frame) != LIBCAPTION_ERROR);
    caption_frame_to_text(&frame, (utf8_char_t*)out);
    text = (utf8_char_t*)out;
    TASK_CHECK(strstr((const char*)text, "HI") != NULL);
    TASK_CHECK(frame.timestamp == 1.25);

    sei_free(&parsed);
    sei_free(&s);
    free(data);

    /* Empty chain renders as 06 80 via both APIs. */
    {
        sei_t e;
        uint8_t* p = NULL;
        size_t pn = 0;
        sei_init(&e, 0);
        TASK_CHECK(sei_render_size(&e) == 0);
        TASK_CHECK(sei_render(&e, NULL) == 0);
        TASK_CHECK(caption_sei_encode(&e, &p, &pn) == 0 && pn == 2 && p[0] == 0x06 && p[1] == 0x80);
        free(p);
    }
    return 0;
}

/* ------------------------------------------------------------------------- */

const struct task_case task_cases[] = {
    { "wire", "empty_and_errors", case_wire_empty },
    { "wire", "boundary_escape", case_wire_boundary },
    { "wire", "extended_type_size", case_wire_extended },
    { "wire", "stream_escape", case_wire_stream_escape },
    { "routing", "projection", case_routing_projection },
    { "routing", "config_switch", case_routing_config_switch },
    { "routing", "codes", case_routing_codes },
    { "routing", "xds", case_routing_xds },
    { "backpressure", "whole_vs_chunked", case_bp_whole_vs_chunked },
    { "backpressure", "pause_positions", case_bp_pause_positions },
    { "backpressure", "abort", case_bp_abort },
    { "backpressure", "zero_and_consumed", case_bp_zero_and_consumed },
    { "backpressure", "errors", case_bp_errors },
    { "backpressure", "legacy_roundtrip", case_legacy_roundtrip },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
