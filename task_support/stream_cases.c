/*
    Task test suite for the streaming fragmented-MP4 reader.

    Five groups registered through check.h:
      defaults  - open/finish contract and trun/tfhd/trex inheritance
      address   - data offset resolution, ordering, gaps and bounds
      timeline  - tfdt, composition offsets, 64-bit times, monotonicity
      stream    - split feeds, sparse/multi-run fragments, 64-bit boxes, pipe
      failure   - malformed input, limits and the persistent failure state

    Every stream is assembled in memory with the small box builder below; the
    initialization segment is produced by the existing MP4E muxer (linked from
    upstream.o) and truncated at the first moof, so codec config parsing goes
    through MP4D_open exactly as in production.
*/
#include "check.h"
#include "mp4d_stream.h"
#include "minimp4.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>

/* ---------------------------------------------------------------------- */
/* byte buffer / box builder                                              */
/* ---------------------------------------------------------------------- */

typedef struct { unsigned char *p; size_t n, cap; } bb;

static void bb_reserve(bb *b, size_t extra)
{
    size_t ncap;
    if (b->n + extra <= b->cap)
        return;
    ncap = b->cap ? b->cap : 128;
    while (ncap < b->n + extra)
        ncap *= 2;
    b->p = (unsigned char *)realloc(b->p, ncap);
    b->cap = ncap;
}

static void bb_raw(bb *b, const void *p, size_t n)
{
    bb_reserve(b, n);
    memcpy(b->p + b->n, p, n);
    b->n += n;
}

static void bb_u8(bb *b, unsigned v) { unsigned char x = (unsigned char)v; bb_raw(b, &x, 1); }
static void bb_u16(bb *b, unsigned v) { unsigned char x[2] = { (unsigned char)(v >> 8), (unsigned char)v }; bb_raw(b, x, 2); }
static void bb_u32(bb *b, uint32_t v) { unsigned char x[4] = { (unsigned char)(v >> 24), (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v }; bb_raw(b, x, 4); }
static void bb_u64(bb *b, uint64_t v) { bb_u32(b, (uint32_t)(v >> 32)); bb_u32(b, (uint32_t)v); }

#define FOURCC(a,b,c,d) (((uint32_t)(a)<<24)|((uint32_t)(b)<<16)|((uint32_t)(c)<<8)|(uint32_t)(d))
#define B_MOOF FOURCC('m','o','o','f')
#define B_MFHD FOURCC('m','f','h','d')
#define B_TRAF FOURCC('t','r','a','f')
#define B_TFHD FOURCC('t','f','h','d')
#define B_TFDT FOURCC('t','f','d','t')
#define B_TRUN FOURCC('t','r','u','n')
#define B_MDAT FOURCC('m','d','a','t')
#define B_FTYP FOURCC('f','t','y','p')
#define B_MOOV FOURCC('m','o','o','v')
#define B_TREX FOURCC('t','r','e','x')

static size_t bb_begin(bb *b, uint32_t type)
{
    size_t start = b->n;
    bb_u32(b, 0);
    bb_u32(b, type);
    return start;
}

static void bb_end(bb *b, size_t start)
{
    uint32_t sz = (uint32_t)(b->n - start);
    b->p[start] = (unsigned char)(sz >> 24);
    b->p[start + 1] = (unsigned char)(sz >> 16);
    b->p[start + 2] = (unsigned char)(sz >> 8);
    b->p[start + 3] = (unsigned char)sz;
}

static int bb_wr(int64_t off, const void *p, size_t n, void *v)
{
    bb *b = (bb *)v;
    if (off < 0 || (size_t)off + n < b->n || (size_t)off + n > 16u * 1024u * 1024u)
        return 1;
    if ((size_t)off + n > b->cap)
        bb_reserve(b, (size_t)off + n - b->n);
    if ((size_t)off > b->n)
        memset(b->p + b->n, 0, (size_t)off - b->n);
    memcpy(b->p + off, p, n);
    if ((size_t)off + n > b->n)
        b->n = (size_t)off + n;
    return 0;
}

/* Build a fragmented file with the production muxer and cut it at the first
   moof, leaving ftyp+moov (with mvex/trex) as the initialization segment. */
static void make_init(bb *out)
{
    static const unsigned char sps[] = {0x67,0x42,0,0x1e,0xe9,1,0x40,0x7b,0x20};
    static const unsigned char pps[] = {0x68,0xce,6,0xe2};
    static const unsigned char asc[] = {0x11,0x90};
    static const unsigned char vid[] = {0,0,0,2,0x65,0x80};
    static const unsigned char aud[] = {0x21,0x10};
    MP4E_track_t t;
    MP4E_mux_t *m;
    int v, a;
    size_t i;
    memset(out, 0, sizeof(*out));
    m = MP4E_open(0, 1, out, bb_wr);
    memset(&t, 0, sizeof(t));
    memcpy(t.language, "und", 4);
    t.track_media_kind = e_video;
    t.time_scale = 90000;
    t.default_duration = 3000;
    t.object_type_indication = MP4_OBJECT_TYPE_AVC;
    t.u.v.width = 16;
    t.u.v.height = 16;
    v = MP4E_add_track(m, &t);
    MP4E_set_sps(m, v, sps, sizeof sps);
    MP4E_set_pps(m, v, pps, sizeof pps);
    memset(&t, 0, sizeof(t));
    memcpy(t.language, "und", 4);
    t.track_media_kind = e_audio;
    t.time_scale = 48000;
    t.default_duration = 1024;
    t.object_type_indication = MP4_OBJECT_TYPE_AUDIO_ISO_IEC_14496_3;
    t.u.a.channelcount = 2;
    a = MP4E_add_track(m, &t);
    MP4E_set_dsi(m, a, asc, sizeof asc);
    MP4E_put_sample(m, v, vid, sizeof vid, 3000, MP4E_SAMPLE_RANDOM_ACCESS);
    MP4E_put_sample(m, a, aud, sizeof aud, 1024, MP4E_SAMPLE_DEFAULT);
    MP4E_close(m);
    for (i = 8; i + 4 <= out->n; i++)
    {
        if (!memcmp(out->p + i, "moof", 4))
        {
            out->n = i - 4;
            return;
        }
    }
    out->n = 0;
}

/* Patch a trex box of the given track inside an init buffer, descending into
   moov/mvex as needed. Pass UINT32_MAX for any field that must stay unchanged. */
static void patch_trex(bb *b, uint32_t track_id, uint32_t desc,
                       uint32_t dur, uint32_t size, uint32_t flags)
{
    size_t pos = 0;
    while (pos + 8 <= b->n)
    {
        uint32_t sz = ((uint32_t)b->p[pos] << 24) | ((uint32_t)b->p[pos+1] << 16) |
                      ((uint32_t)b->p[pos+2] << 8) | b->p[pos+3];
        uint32_t type = ((uint32_t)b->p[pos+4] << 24) | ((uint32_t)b->p[pos+5] << 16) |
                        ((uint32_t)b->p[pos+6] << 8) | b->p[pos+7];
        if (sz < 8 || pos + sz > b->n)
            return;
        if (type == B_TREX && sz >= 32)
        {
            uint32_t id = ((uint32_t)b->p[pos+12] << 24) | ((uint32_t)b->p[pos+13] << 16) |
                          ((uint32_t)b->p[pos+14] << 8) | b->p[pos+15];
            if (id == track_id)
            {
                if (desc != UINT32_MAX) { b->p[pos+16] = (unsigned char)(desc>>24); b->p[pos+17] = (unsigned char)(desc>>16); b->p[pos+18] = (unsigned char)(desc>>8); b->p[pos+19] = (unsigned char)desc; }
                if (dur != UINT32_MAX) { b->p[pos+20] = (unsigned char)(dur>>24); b->p[pos+21] = (unsigned char)(dur>>16); b->p[pos+22] = (unsigned char)(dur>>8); b->p[pos+23] = (unsigned char)dur; }
                if (size != UINT32_MAX) { b->p[pos+24] = (unsigned char)(size>>24); b->p[pos+25] = (unsigned char)(size>>16); b->p[pos+26] = (unsigned char)(size>>8); b->p[pos+27] = (unsigned char)size; }
                if (flags != UINT32_MAX) { b->p[pos+28] = (unsigned char)(flags>>24); b->p[pos+29] = (unsigned char)(flags>>16); b->p[pos+30] = (unsigned char)(flags>>8); b->p[pos+31] = (unsigned char)flags; }
            }
        } else if (type == B_MOOV || type == FOURCC('m','v','e','x'))
        {
            bb sub;
            sub.p = b->p + pos + 8;
            sub.n = (size_t)sz - 8;
            sub.cap = sub.n;
            patch_trex(&sub, track_id, desc, dur, size, flags);
        }
        pos += sz;
    }
}

/* ---------------------------------------------------------------------- */
/* fragment spec builder                                                  */
/* ---------------------------------------------------------------------- */

#define TFHD_BASE_DATA_OFFSET        0x000001u
#define TFHD_SAMPLE_DESC_INDEX       0x000002u
#define TFHD_DEFAULT_DUR             0x000008u
#define TFHD_DEFAULT_SIZE            0x000010u
#define TFHD_DEFAULT_FLAGS           0x000020u
#define TFHD_DEFAULT_BASE_IS_MOOF    0x020000u

#define TRUN_DATA_OFFSET             0x000001u
#define TRUN_FIRST_FLAGS             0x000004u
#define TRUN_DUR                     0x000100u
#define TRUN_SIZE                    0x000200u
#define TRUN_FLAGS                   0x000400u
#define TRUN_CTTS                    0x000800u

#define MAX_TRUNS 4
#define MAX_SAMPLES 64

typedef struct
{
    uint32_t duration, size, flags;
    int32_t ctts;                    /* meaningful when the trun carries ctts */
} spec_sample;

typedef struct
{
    uint32_t trun_flags;
    int has_data_offset;
    int32_t data_offset;
    int has_first_flags;
    uint32_t first_sample_flags;
    spec_sample samples[MAX_SAMPLES];
    uint32_t sample_count;
    size_t offset_patch;             /* builder bookkeeping */
} trun_spec;

typedef struct
{
    uint32_t track_id;
    int has_tfdt;
    int tfdt_v1;
    uint64_t tfdt;
    int base_is_moof;
    int has_explicit_base;
    uint64_t explicit_base;
    int has_desc_index;
    uint32_t desc_index;
    int has_default_dur, has_default_size, has_default_flags;
    uint32_t default_dur, default_size, default_flags;
    trun_spec truns[MAX_TRUNS];
    uint32_t trun_count;
} traf_spec;

typedef struct { uint32_t traf, trun, gap_before; } layout_item;

static unsigned char sample_byte(uint32_t traf, uint32_t trun, uint32_t k, uint32_t i)
{
    return (unsigned char)(0x40u + traf * 17u + trun * 7u + k * 5u + i);
}

static void put_pattern(bb *b, uint32_t traf, uint32_t trun, uint32_t k, uint32_t size)
{
    uint32_t i;
    for (i = 0; i < size; i++)
        bb_u8(b, sample_byte(traf, trun, k, i));
}

/* Serialize one moof, recording the data_offset placeholder byte offset for
   every trun that carries one. */
static void serialize_moof(bb *m, traf_spec *trafs, uint32_t ntraf,
                           uint32_t seq)
{
    uint32_t i, j;
    size_t moof = bb_begin(m, B_MOOF);
    {
        size_t mfhd = bb_begin(m, B_MFHD);
        bb_u32(m, 0);
        bb_u32(m, seq);
        bb_end(m, mfhd);
    }
    for (i = 0; i < ntraf; i++)
    {
        traf_spec *ts = &trafs[i];
        uint32_t tf = 0;
        size_t traf = bb_begin(m, B_TRAF);
        size_t tfhd = bb_begin(m, B_TFHD);
        if (ts->has_explicit_base) tf |= TFHD_BASE_DATA_OFFSET;
        if (ts->has_desc_index) tf |= TFHD_SAMPLE_DESC_INDEX;
        if (ts->has_default_dur) tf |= TFHD_DEFAULT_DUR;
        if (ts->has_default_size) tf |= TFHD_DEFAULT_SIZE;
        if (ts->has_default_flags) tf |= TFHD_DEFAULT_FLAGS;
        if (ts->base_is_moof) tf |= TFHD_DEFAULT_BASE_IS_MOOF;
        bb_u32(m, tf);
        bb_u32(m, ts->track_id);
        if (ts->has_explicit_base) bb_u64(m, ts->explicit_base);
        if (ts->has_desc_index) bb_u32(m, ts->desc_index);
        if (ts->has_default_dur) bb_u32(m, ts->default_dur);
        if (ts->has_default_size) bb_u32(m, ts->default_size);
        if (ts->has_default_flags) bb_u32(m, ts->default_flags);
        bb_end(m, tfhd);

        if (ts->has_tfdt)
        {
            size_t tfdt = bb_begin(m, B_TFDT);
            bb_u32(m, ts->tfdt_v1 ? 0x01000000u : 0);
            if (ts->tfdt_v1)
                bb_u64(m, ts->tfdt);
            else
                bb_u32(m, (uint32_t)ts->tfdt);
            bb_end(m, tfdt);
        }

        for (j = 0; j < ts->trun_count; j++)
        {
            trun_spec *rs = &ts->truns[j];
            size_t trun = bb_begin(m, B_TRUN);
            bb_u32(m, rs->trun_flags);
            bb_u32(m, rs->sample_count);
            if (rs->trun_flags & TRUN_DATA_OFFSET)
            {
                rs->offset_patch = m->n;
                bb_u32(m, 0);
            }
            if (rs->trun_flags & TRUN_FIRST_FLAGS)
                bb_u32(m, rs->has_first_flags ? rs->first_sample_flags : 0);
            {
                uint32_t k;
                for (k = 0; k < rs->sample_count; k++)
                {
                    const spec_sample *s = &rs->samples[k];
                    if (rs->trun_flags & TRUN_DUR) bb_u32(m, s->duration);
                    if (rs->trun_flags & TRUN_SIZE) bb_u32(m, s->size);
                    if (rs->trun_flags & TRUN_FLAGS) bb_u32(m, s->flags);
                    if (rs->trun_flags & TRUN_CTTS) bb_u32(m, (uint32_t)s->ctts);
                }
            }
            bb_end(m, trun);
        }
        bb_end(m, traf);
    }
    bb_end(m, moof);
}

/* Append one moof+mdat fragment. Returns the absolute offset of the moof. */
static uint64_t build_frag(bb *out, traf_spec *trafs, uint32_t ntraf,
                           const layout_item *layout, uint32_t nlayout,
                           int mdat64, int emit_mdat, uint32_t seq)
{
    bb m = {0, 0, 0};
    uint64_t moof_start = out->n;
    uint64_t mdat_hdr = mdat64 ? 16 : 8;
    uint64_t payload_start, cursor;
    uint64_t run_start[MAX_TRUNS * 8];
    uint32_t li, i, j;
    serialize_moof(&m, trafs, ntraf, seq);
    payload_start = moof_start + m.n + mdat_hdr;
    cursor = payload_start;

    for (li = 0; li < nlayout; li++)
    {
        const layout_item *it = &layout[li];
        trun_spec *rs = &trafs[it->traf].truns[it->trun];
        cursor += it->gap_before;
        run_start[li] = cursor;
        for (j = 0; j < rs->sample_count; j++)
            cursor += rs->samples[j].size;
    }

    /* patch data offsets relative to each traf's base */
    for (i = 0; i < ntraf; i++)
    {
        uint64_t base;
        if (trafs[i].has_explicit_base)
            base = trafs[i].explicit_base;
        else
            base = moof_start;             /* default-base-is-moof */
        for (j = 0; j < trafs[i].trun_count; j++)
        {
            trun_spec *rs = &trafs[i].truns[j];
            if (!(rs->trun_flags & TRUN_DATA_OFFSET))
                continue;
            if (rs->has_data_offset)
            {
                int32_t v = rs->data_offset;
                m.p[rs->offset_patch] = (unsigned char)((uint32_t)v >> 24);
                m.p[rs->offset_patch + 1] = (unsigned char)((uint32_t)v >> 16);
                m.p[rs->offset_patch + 2] = (unsigned char)((uint32_t)v >> 8);
                m.p[rs->offset_patch + 3] = (unsigned char)(uint32_t)v;
            } else
            {
                /* find this run's layout entry */
                uint64_t start = 0;
                int found = 0;
                for (li = 0; li < nlayout; li++)
                    if (layout[li].traf == i && layout[li].trun == j)
                    { start = run_start[li]; found = 1; break; }
                if (!found)
                    abort();
                {
                    int64_t off = (int64_t)(start - base);
                    uint32_t v = (uint32_t)off;
                    m.p[rs->offset_patch] = (unsigned char)(v >> 24);
                    m.p[rs->offset_patch + 1] = (unsigned char)(v >> 16);
                    m.p[rs->offset_patch + 2] = (unsigned char)(v >> 8);
                    m.p[rs->offset_patch + 3] = (unsigned char)v;
                }
            }
        }
    }

    bb_raw(out, m.p, m.n);
    free(m.p);
    if (!emit_mdat)
        return moof_start;

    {
        size_t mdat_pos = out->n;
        if (mdat64)
        {
            bb_u32(out, 1);
            bb_u32(out, B_MDAT);
            bb_u64(out, 0);                 /* largesize placeholder */
        } else
        {
            bb_u32(out, 0);
            bb_u32(out, B_MDAT);
        }
        for (li = 0; li < nlayout; li++)
        {
            const layout_item *it = &layout[li];
            trun_spec *rs = &trafs[it->traf].truns[it->trun];
            for (j = 0; j < it->gap_before; j++)
                bb_u8(out, 0xEE);
            for (j = 0; j < rs->sample_count; j++)
                put_pattern(out, it->traf, it->trun, j, rs->samples[j].size);
        }
        if (mdat64)
        {
            uint64_t sz = out->n - mdat_pos;
            out->p[mdat_pos + 8] = (unsigned char)(sz >> 56);
            out->p[mdat_pos + 9] = (unsigned char)(sz >> 48);
            out->p[mdat_pos + 10] = (unsigned char)(sz >> 40);
            out->p[mdat_pos + 11] = (unsigned char)(sz >> 32);
            out->p[mdat_pos + 12] = (unsigned char)(sz >> 24);
            out->p[mdat_pos + 13] = (unsigned char)(sz >> 16);
            out->p[mdat_pos + 14] = (unsigned char)(sz >> 8);
            out->p[mdat_pos + 15] = (unsigned char)sz;
        } else
        {
            uint32_t sz = (uint32_t)(out->n - mdat_pos);
            out->p[mdat_pos] = (unsigned char)(sz >> 24);
            out->p[mdat_pos + 1] = (unsigned char)(sz >> 16);
            out->p[mdat_pos + 2] = (unsigned char)(sz >> 8);
            out->p[mdat_pos + 3] = (unsigned char)sz;
        }
    }
    return moof_start;
}

static void bb_free(bb *b) { free(b->p); b->p = NULL; b->n = b->cap = 0; }

/* ---------------------------------------------------------------------- */
/* receiving side                                                         */
/* ---------------------------------------------------------------------- */

#define RX_MAX 512
#define RX_PAY 64

typedef struct
{
    MP4D_stream_sample_t s[RX_MAX];
    unsigned char pay[RX_MAX][RX_PAY];
    size_t payn[RX_MAX];
    int n;
    int fail_after;                    /* return failure once n reaches this */
} rx;

static int rx_cb(const MP4D_stream_sample_t *s, const unsigned char *p, void *tok)
{
    rx *r = (rx *)tok;
    if (r->n >= RX_MAX)
        return 1;
    r->s[r->n] = *s;
    if (s->size > RX_PAY)
        return 1;
    memcpy(r->pay[r->n], p, s->size);
    r->payn[r->n] = s->size;
    r->n++;
    if (r->fail_after >= 0 && r->n == r->fail_after)
        return 1;
    return 0;
}

static rx rx_new(void)
{
    rx r;
    memset(&r, 0, sizeof(r));
    r.fail_after = -1;
    return r;
}

#define ST_LIMIT 1048576u

/* Feed a whole buffer in fixed-size chunks. Returns the first negative
   result, or 0 when every chunk was accepted. */
static int feed_chunks(MP4D_stream_t *st, const bb *b, size_t chunk)
{
    size_t k;
    if (chunk == 0)
        chunk = b->n ? b->n : 1;
    for (k = 0; k < b->n; k += chunk)
    {
        size_t n = b->n - k;
        int rc;
        if (n > chunk)
            n = chunk;
        rc = MP4D_stream_feed(st, b->p + k, n);
        if (rc < 0)
            return rc;
    }
    return 0;
}

static int run_ok(const bb *b, rx *r, size_t chunk)
{
    MP4D_stream_t *st = MP4D_stream_open(ST_LIMIT, rx_cb, r);
    int ok;
    if (!st)
        return 0;
    ok = feed_chunks(st, b, chunk) == 0 && MP4D_stream_finish(st) == 0;
    MP4D_stream_close(st);
    return ok;
}

/* Expect parsing to fail at feed or finish time. */
static int run_fails(const bb *b, size_t chunk)
{
    rx r = rx_new();
    MP4D_stream_t *st = MP4D_stream_open(ST_LIMIT, rx_cb, &r);
    int rc;
    if (!st)
        return 0;
    rc = feed_chunks(st, b, chunk);
    if (rc >= 0)
        rc = MP4D_stream_finish(st);
    MP4D_stream_close(st);
    return rc < 0;
}

static int run_fails_limit(const bb *b, size_t limit, size_t chunk)
{
    rx r = rx_new();
    MP4D_stream_t *st = MP4D_stream_open(limit, rx_cb, &r);
    int rc;
    if (!st)
        return 0;
    rc = feed_chunks(st, b, chunk);
    if (rc >= 0)
        rc = MP4D_stream_finish(st);
    MP4D_stream_close(st);
    return rc < 0;
}

/* Build the standard one-traf, one-trun fragment spec. */
static traf_spec one_traf(uint32_t track_id, uint32_t trun_flags,
                          const spec_sample *samples, uint32_t count,
                          int base_is_moof)
{
    traf_spec t;
    memset(&t, 0, sizeof(t));
    t.track_id = track_id;
    t.base_is_moof = base_is_moof;
    t.trun_count = 1;
    t.truns[0].trun_flags = trun_flags | TRUN_DATA_OFFSET;
    t.truns[0].sample_count = count;
    memcpy(t.truns[0].samples, samples, count * sizeof(spec_sample));
    return t;
}

static spec_sample mk_sample(uint32_t dur, uint32_t size, uint32_t flags, int32_t ctts)
{
    spec_sample s;
    s.duration = dur;
    s.size = size;
    s.flags = flags;
    s.ctts = ctts;
    return s;
}

static int payload_matches(const rx *r, int idx, uint32_t tf, uint32_t tr, uint32_t k)
{
    uint32_t i;
    if ((uint32_t)r->payn[idx] != r->s[idx].size)
        return 0;
    for (i = 0; i < r->payn[idx]; i++)
        if (r->pay[idx][i] != sample_byte(tf, tr, k, i))
            return 0;
    return 1;
}

/* ====================================================================== */
/* defaults group                                                         */
/* ====================================================================== */

static int case_open_contract(void)
{
    MP4D_stream_t *st;
    TASK_CHECK(MP4D_stream_open(0, rx_cb, NULL) == NULL);
    TASK_CHECK(MP4D_stream_open(ST_LIMIT, NULL, NULL) == NULL);
    st = MP4D_stream_open(ST_LIMIT, rx_cb, NULL);
    TASK_CHECK(st != NULL);
    TASK_CHECK(MP4D_stream_feed(st, NULL, 0) == 0);
    MP4D_stream_close(st);
    MP4D_stream_close(NULL);              /* must be safe */
    return 0;
}

/* Full muxer-produced fragmented file, same shape as the fixture. */
static void make_full_mp4e(bb *out)
{
    static const unsigned char sps[] = {0x67,0x42,0,0x1e,0xe9,1,0x40,0x7b,0x20};
    static const unsigned char pps[] = {0x68,0xce,6,0xe2};
    static const unsigned char asc[] = {0x11,0x90};
    static const unsigned char vid[] = {0,0,0,2,0x65,0x80};
    static const unsigned char aud[] = {0x21,0x10};
    MP4E_track_t t;
    MP4E_mux_t *m;
    int v, a, i;
    memset(out, 0, sizeof(*out));
    m = MP4E_open(0, 1, out, bb_wr);
    memset(&t, 0, sizeof(t));
    memcpy(t.language, "und", 4);
    t.track_media_kind = e_video; t.time_scale = 90000; t.default_duration = 3000;
    t.object_type_indication = MP4_OBJECT_TYPE_AVC;
    t.u.v.width = 16; t.u.v.height = 16;
    v = MP4E_add_track(m, &t);
    MP4E_set_sps(m, v, sps, sizeof sps);
    MP4E_set_pps(m, v, pps, sizeof pps);
    memset(&t, 0, sizeof(t));
    memcpy(t.language, "und", 4);
    t.track_media_kind = e_audio; t.time_scale = 48000; t.default_duration = 1024;
    t.object_type_indication = MP4_OBJECT_TYPE_AUDIO_ISO_IEC_14496_3;
    t.u.a.channelcount = 2;
    a = MP4E_add_track(m, &t);
    MP4E_set_dsi(m, a, asc, sizeof asc);
    for (i = 0; i < 2; i++)
    {
        MP4E_put_sample(m, v, vid, sizeof vid, 3000, MP4E_SAMPLE_RANDOM_ACCESS);
        MP4E_put_sample(m, a, aud, sizeof aud, 1024, MP4E_SAMPLE_DEFAULT);
    }
    MP4E_close(m);
}

static int case_muxer_file(void)
{
    bb full;
    rx r = rx_new();
    static const size_t chunks[] = {1, 3, 7, 64, 0};
    unsigned ci;
    make_full_mp4e(&full);
    for (ci = 0; ci < sizeof(chunks)/sizeof(chunks[0]); ci++)
    {
        r = rx_new();
        TASK_CHECK(run_ok(&full, &r, chunks[ci]));
        TASK_CHECK(r.n == 4);
        TASK_CHECK(r.s[0].track_id == 1 && r.s[0].timescale == 90000);
        TASK_CHECK(r.s[0].dts == 0 && r.s[0].pts == 0);
        TASK_CHECK(r.s[0].duration == 3000 && r.s[0].size == 6);
        TASK_CHECK(r.s[0].flags == 0x02000000u);
        TASK_CHECK(r.s[1].track_id == 2 && r.s[1].timescale == 48000);
        TASK_CHECK(r.s[1].flags == 0 && r.s[1].size == 2);
        TASK_CHECK(r.s[2].dts == 3000 && r.s[3].dts == 1024);
    }
    bb_free(&full);
    return 0;
}

/* trun > tfhd > trex inheritance for duration/size/flags. */
static int case_inheritance(void)
{
    bb b;
    rx r;
    spec_sample s1[1], s2[1], s3[1];
    traf_spec t1, t2, t3;
    layout_item lay;

    make_init(&b);
    /* give trex for track 1 a nonzero default size/flags/duration */
    patch_trex(&b, 1, UINT32_MAX, 1111u, 5u, 0x00010000u);

    /* traf 1: trun carries nothing per-sample, tfhd carries nothing either:
       everything falls through to trex. The spec size is only used to lay
       down the mdat bytes; the trun itself omits it. */
    s1[0] = mk_sample(0, 5, 0, 0);
    t1 = one_traf(1, 0, s1, 1, 1);
    lay.traf = 0; lay.trun = 0; lay.gap_before = 0;
    build_frag(&b, &t1, 1, &lay, 1, 0, 1, 1);

    /* traf 2: tfhd defaults override trex; trun has no per-sample fields */
    s2[0] = mk_sample(0, 4, 0, 0);
    t2 = one_traf(2, 0, s2, 1, 1);
    t2.has_default_dur = 1; t2.default_dur = 2222;
    t2.has_default_size = 1; t2.default_size = 4;
    t2.has_default_flags = 1; t2.default_flags = 0x01000000;
    lay.traf = 0;
    build_frag(&b, &t2, 1, &lay, 1, 0, 1, 2);

    /* traf 3: trun fields override the tfhd defaults */
    s3[0] = mk_sample(3333, 3, 0x04000000, 0);
    t3 = one_traf(1, TRUN_DUR | TRUN_SIZE | TRUN_FLAGS, s3, 1, 1);
    t3.has_default_dur = 1; t3.default_dur = 2222;
    t3.has_default_size = 1; t3.default_size = 4;
    t3.has_default_flags = 1; t3.default_flags = 0x01000000;
    lay.traf = 0;
    build_frag(&b, &t3, 1, &lay, 1, 0, 1, 3);

    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 1));
    TASK_CHECK(r.n == 3);
    /* sample 0: everything inherited from trex */
    TASK_CHECK(r.s[0].track_id == 1);
    TASK_CHECK(r.s[0].duration == 1111 && r.s[0].size == 5);
    TASK_CHECK(r.s[0].flags == 0x00010000u);
    TASK_CHECK(payload_matches(&r, 0, 0, 0, 0));
    /* sample 1: tfhd defaults override trex */
    TASK_CHECK(r.s[1].track_id == 2);
    TASK_CHECK(r.s[1].duration == 2222 && r.s[1].size == 4);
    TASK_CHECK(r.s[1].flags == 0x01000000u);
    /* sample 2: trun entries override the tfhd defaults */
    TASK_CHECK(r.s[2].track_id == 1);
    TASK_CHECK(r.s[2].duration == 3333 && r.s[2].size == 3);
    TASK_CHECK(r.s[2].flags == 0x04000000u);
    bb_free(&b);
    return 0;
}

static int case_finish_contract(void)
{
    bb b;
    rx r = rx_new();
    MP4D_stream_t *st;
    make_init(&b);
    st = MP4D_stream_open(ST_LIMIT, rx_cb, &r);
    TASK_CHECK(st != NULL);
    TASK_CHECK(feed_chunks(st, &b, 5) == 0);
    TASK_CHECK(MP4D_stream_finish(st) == 0);
    TASK_CHECK(MP4D_stream_finish(st) == 0);     /* idempotent */
    TASK_CHECK(MP4D_stream_feed(st, NULL, 0) == 0);
    {
        unsigned char x = 0;
        TASK_CHECK(MP4D_stream_feed(st, &x, 1) < 0);   /* nonempty after finish */
    }
    MP4D_stream_close(st);
    bb_free(&b);
    return 0;
}

static int case_callback_failure(void)
{
    bb b;
    spec_sample s[2] = { mk_sample(10, 3, 0, 0), mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 2, 1);
    layout_item lay = {0, 0, 0};
    MP4D_stream_t *st;
    rx r = rx_new();
    int rc;
    make_init(&b);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    r.fail_after = 1;                            /* fail after the first sample */
    st = MP4D_stream_open(ST_LIMIT, rx_cb, &r);
    rc = feed_chunks(st, &b, 4);
    TASK_CHECK(rc < 0);
    TASK_CHECK(MP4D_stream_feed(st, b.p, 1) < 0);      /* persistent */
    TASK_CHECK(MP4D_stream_finish(st) < 0);
    TASK_CHECK(r.n == 1);                        /* nothing more delivered */
    MP4D_stream_close(st);
    bb_free(&b);
    return 0;
}

/* ====================================================================== */
/* address group                                                          */
/* ====================================================================== */

static int case_default_base_and_explicit(void)
{
    bb b1, b2;
    rx r1, r2;
    spec_sample s[1] = { mk_sample(100, 4, 0x02000000, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE | TRUN_FLAGS, s, 1, 1);
    layout_item lay = {0, 0, 0};
    uint64_t moof_start;

    make_init(&b1);
    build_frag(&b1, &t, 1, &lay, 1, 0, 1, 1);
    r1 = rx_new();
    TASK_CHECK(run_ok(&b1, &r1, 1));
    TASK_CHECK(r1.n == 1 && r1.s[0].size == 4);
    TASK_CHECK(payload_matches(&r1, 0, 0, 0, 0));

    make_init(&b2);
    moof_start = b2.n;
    t.base_is_moof = 0;
    t.has_explicit_base = 1;
    t.explicit_base = moof_start;               /* same value, explicit form */
    build_frag(&b2, &t, 1, &lay, 1, 0, 1, 1);
    r2 = rx_new();
    TASK_CHECK(run_ok(&b2, &r2, 7));
    TASK_CHECK(r2.n == 1 && r2.s[0].dts == 0);
    bb_free(&b1);
    bb_free(&b2);
    return 0;
}

static int case_negative_offset(void)
{
    bb probe, bok, bbad;
    rx r;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 2};                /* two gap bytes before sample */
    uint64_t payload_start = 0, payload_end = 0, base;

    /* A negative trun data offset needs an explicit tfhd base-data-offset
       that lies after the sample. Probe once to learn the fixed moof/mdat
       geometry (it only depends on the flag set, not the base value). */
    make_init(&probe);
    t.base_is_moof = 0;
    t.has_explicit_base = 1;
    t.explicit_base = 0;                        /* placeholder */
    build_frag(&probe, &t, 1, &lay, 1, 0, 1, 1);
    {
        size_t pos = 0;
        while (pos + 8 <= probe.n)
        {
            uint32_t ty = ((uint32_t)probe.p[pos+4]<<24)|((uint32_t)probe.p[pos+5]<<16)|
                          ((uint32_t)probe.p[pos+6]<<8)|probe.p[pos+7];
            uint32_t sz = ((uint32_t)probe.p[pos]<<24)|((uint32_t)probe.p[pos+1]<<16)|
                          ((uint32_t)probe.p[pos+2]<<8)|probe.p[pos+3];
            if (ty == B_MDAT)
            {
                payload_start = pos + 8;
                payload_end = pos + sz;
                break;
            }
            pos += sz;
        }
    }
    /* anchor just past the mdat payload; run start is payload+2, so the trun
       data offset works out to -3 */
    base = payload_end;
    TASK_CHECK(base > payload_start + 2);
    bb_free(&probe);

    make_init(&bok);
    t.explicit_base = base;
    build_frag(&bok, &t, 1, &lay, 1, 0, 1, 1);
    r = rx_new();
    TASK_CHECK(run_ok(&bok, &r, 3));
    TASK_CHECK(r.n == 1);
    TASK_CHECK(payload_matches(&r, 0, 0, 0, 0));

    /* an offset whose magnitude underflows the base must be rejected */
    make_init(&bbad);
    t.has_explicit_base = 0;
    t.base_is_moof = 1;
    t.truns[0].has_data_offset = 1;
    t.truns[0].data_offset = -100000;
    build_frag(&bbad, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&bbad, 4));
    bb_free(&bok);
    bb_free(&bbad);
    return 0;
}

static int case_omitted_offset_continues(void)
{
    bb bok, bbad;
    rx r;
    spec_sample s[2] = { mk_sample(10, 3, 0, 0), mk_sample(10, 4, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 2, 1);
    layout_item lay[2] = {{0, 0, 0}, {0, 1, 0}};
    make_init(&bok);
    /* split into two truns; the second one omits data_offset */
    t.trun_count = 2;
    t.truns[1] = t.truns[0];
    t.truns[0].sample_count = 1;
    t.truns[1].sample_count = 1;
    t.truns[1].trun_flags = (TRUN_DUR | TRUN_SIZE) & ~TRUN_DATA_OFFSET;
    t.truns[1].samples[0] = s[1];
    build_frag(&bok, &t, 1, lay, 2, 0, 1, 1);
    r = rx_new();
    TASK_CHECK(run_ok(&bok, &r, 1));
    TASK_CHECK(r.n == 2);
    TASK_CHECK(r.s[0].size == 3 && r.s[1].size == 4);
    TASK_CHECK(r.s[1].dts == 10);              /* chains across truns */
    TASK_CHECK(payload_matches(&r, 0, 0, 0, 0));
    TASK_CHECK(payload_matches(&r, 1, 0, 1, 0));

    /* first run without any offset and no previous run: reject */
    make_init(&bbad);
    t.truns[0].trun_flags = TRUN_DUR | TRUN_SIZE;
    t.trun_count = 1;
    t.truns[0].sample_count = 1;
    build_frag(&bbad, &t, 1, lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&bbad, 2));
    bb_free(&bok);
    bb_free(&bbad);
    return 0;
}

static int case_address_order_and_gaps(void)
{
    bb b;
    rx r;
    spec_sample sv[1] = { mk_sample(3000, 4, 0x02000000, 0) };
    spec_sample sa[1] = { mk_sample(1024, 2, 0, 0) };
    traf_spec ts[2];
    layout_item lay[2];
    make_init(&b);
    ts[0] = one_traf(2, TRUN_DUR | TRUN_SIZE | TRUN_FLAGS, sa, 1, 1); /* audio declared first */
    ts[1] = one_traf(1, TRUN_DUR | TRUN_SIZE | TRUN_FLAGS, sv, 1, 1); /* video second */
    /* but the video bytes are laid out first, with a gap before the audio */
    lay[0].traf = 1; lay[0].trun = 0; lay[0].gap_before = 0;
    lay[1].traf = 0; lay[1].trun = 0; lay[1].gap_before = 3;
    build_frag(&b, ts, 2, lay, 2, 0, 1, 1);
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 5));
    TASK_CHECK(r.n == 2);
    TASK_CHECK(r.s[0].track_id == 1);          /* address order, not traf order */
    TASK_CHECK(r.s[1].track_id == 2);
    TASK_CHECK(payload_matches(&r, 0, 1, 0, 0));
    TASK_CHECK(payload_matches(&r, 1, 0, 0, 0));
    bb_free(&b);
    return 0;
}

static int case_overlap_rejected(void)
{
    bb b;
    spec_sample s1[1] = { mk_sample(10, 4, 0, 0) };
    spec_sample s2[1] = { mk_sample(10, 4, 0, 0) };
    traf_spec ts[2];
    layout_item lay[2];
    make_init(&b);
    ts[0] = one_traf(1, TRUN_DUR | TRUN_SIZE, s1, 1, 1);
    ts[1] = one_traf(2, TRUN_DUR | TRUN_SIZE, s2, 1, 1);
    lay[0].traf = 0; lay[0].trun = 0; lay[0].gap_before = 0;
    lay[1].traf = 1; lay[1].trun = 0; lay[1].gap_before = 0;
    /* second run starts inside the first: force its offset after building */
    build_frag(&b, ts, 2, lay, 2, 0, 1, 1);
    {
        size_t pos, trun_seen = 0;
        for (pos = 0; pos + 8 <= b.n; pos++)
        {
            uint32_t ty = ((uint32_t)b.p[pos+4]<<24)|((uint32_t)b.p[pos+5]<<16)|
                          ((uint32_t)b.p[pos+6]<<8)|b.p[pos+7];
            if (ty != B_TRUN)
                continue;
            if (trun_seen++ != 1)
                continue;
            /* trun: header(8) + version/flags(4) + sample_count(4) = data_offset */
            {
                uint32_t v = ((uint32_t)b.p[pos+16]<<24)|((uint32_t)b.p[pos+17]<<16)|
                             ((uint32_t)b.p[pos+18]<<8)|b.p[pos+19];
                v -= 2;                         /* overlap by two bytes */
                b.p[pos+16] = (unsigned char)(v>>24);
                b.p[pos+17] = (unsigned char)(v>>16);
                b.p[pos+18] = (unsigned char)(v>>8);
                b.p[pos+19] = (unsigned char)v;
            }
            break;
        }
    }
    TASK_CHECK(run_fails(&b, 8));
    bb_free(&b);
    return 0;
}

static int case_mdat_bounds_rejected(void)
{
    bb bout, bbefore;
    spec_sample s[1] = { mk_sample(10, 4, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&bout);
    t.truns[0].has_data_offset = 1;
    t.truns[0].data_offset = 100000;            /* runs past the mdat end */
    build_frag(&bout, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&bout, 6));

    make_init(&bbefore);
    t.truns[0].data_offset = -200;              /* resolves before the mdat */
    build_frag(&bbefore, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&bbefore, 6));
    bb_free(&bout);
    bb_free(&bbefore);
    return 0;
}

static int case_mdat_without_moof(void)
{
    bb b;
    make_init(&b);
    bb_u32(&b, 16);
    bb_u32(&b, B_MDAT);
    bb_u32(&b, 0x11223344);
    bb_u32(&b, 0x55667788);
    TASK_CHECK(run_fails(&b, 3));
    bb_free(&b);
    return 0;
}

static int case_implicit_base_rejected(void)
{
    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    t.base_is_moof = 0;                         /* no base information at all */
    t.truns[0].trun_flags = TRUN_DUR | TRUN_SIZE;   /* and no data_offset */
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&b, 5));
    bb_free(&b);
    return 0;
}

/* ====================================================================== */
/* timeline group                                                         */
/* ====================================================================== */

static int case_tfdt_versions(void)
{
    bb b0, b1;
    rx r0, r1;
    spec_sample s[1] = { mk_sample(100, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    uint64_t big = (uint64_t)1 << 40;

    make_init(&b0);
    t.has_tfdt = 1; t.tfdt_v1 = 0; t.tfdt = 5000;
    build_frag(&b0, &t, 1, &lay, 1, 0, 1, 1);
    r0 = rx_new();
    TASK_CHECK(run_ok(&b0, &r0, 4));
    TASK_CHECK(r0.s[0].dts == 5000);

    make_init(&b1);
    t.tfdt_v1 = 1; t.tfdt = big;
    build_frag(&b1, &t, 1, &lay, 1, 0, 1, 1);
    r1 = rx_new();
    TASK_CHECK(run_ok(&b1, &r1, 4));
    TASK_CHECK(r1.s[0].dts == big);
    bb_free(&b0);
    bb_free(&b1);
    return 0;
}

static int case_tfdt_omission_and_jump(void)
{
    bb b;
    rx r;
    spec_sample s1[1] = { mk_sample(100, 3, 0, 0) };
    spec_sample s2[1] = { mk_sample(100, 3, 0, 0) };
    traf_spec t1 = one_traf(1, TRUN_DUR | TRUN_SIZE, s1, 1, 1);
    traf_spec t2 = one_traf(1, TRUN_DUR | TRUN_SIZE, s2, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    /* first fragment: no tfdt, starts at zero */
    build_frag(&b, &t1, 1, &lay, 1, 0, 1, 1);
    /* second fragment: explicit forward jump to 5000 */
    t2.has_tfdt = 1; t2.tfdt_v1 = 0; t2.tfdt = 5000;
    build_frag(&b, &t2, 1, &lay, 1, 0, 1, 2);
    /* third fragment: no tfdt, continues from 5100 */
    build_frag(&b, &t1, 1, &lay, 1, 0, 1, 3);
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 1));
    TASK_CHECK(r.n == 3);
    TASK_CHECK(r.s[0].dts == 0 && r.s[1].dts == 5000 && r.s[2].dts == 5100);
    bb_free(&b);
    return 0;
}

static int case_backward_tfdt_rejected(void)
{
    bb b;
    spec_sample s1[1] = { mk_sample(100, 3, 0, 0) };
    spec_sample s2[1] = { mk_sample(100, 3, 0, 0) };
    traf_spec t1 = one_traf(1, TRUN_DUR | TRUN_SIZE, s1, 1, 1);
    traf_spec t2 = one_traf(1, TRUN_DUR | TRUN_SIZE, s2, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    t1.has_tfdt = 1; t1.tfdt = 5000;
    build_frag(&b, &t1, 1, &lay, 1, 0, 1, 1);
    t2.has_tfdt = 1; t2.tfdt = 4999;             /* backwards */
    build_frag(&b, &t2, 1, &lay, 1, 0, 1, 2);
    TASK_CHECK(run_fails(&b, 9));
    bb_free(&b);
    return 0;
}

static int case_composition_offsets(void)
{
    bb b;
    rx r;
    spec_sample sv0[2] = { mk_sample(100, 3, 0, 2000), mk_sample(100, 3, 0, (int32_t)0xFFFFFF00u) };
    traf_spec t;
    layout_item lay = {0, 0, 0};
    make_init(&b);
    /* trun version 0: ctts is unsigned */
    t = one_traf(1, TRUN_DUR | TRUN_SIZE | TRUN_CTTS, sv0, 2, 1);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 2));
    TASK_CHECK(r.n == 2);
    TASK_CHECK(r.s[0].dts == 0 && r.s[0].pts == 2000);
    TASK_CHECK(r.s[1].dts == 100);
    TASK_CHECK(r.s[1].pts == (int64_t)100 + (int64_t)(uint32_t)0xFFFFFF00u);

    /* trun version 1: same bit pattern is signed (negative) */
    bb_free(&b);
    make_init(&b);
    {
        size_t pos = 0;
        t = one_traf(1, TRUN_DUR | TRUN_SIZE | TRUN_CTTS, sv0, 2, 1);
        build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
        while (pos + 8 <= b.n)
        {
            uint32_t ty = ((uint32_t)b.p[pos+4]<<24)|((uint32_t)b.p[pos+5]<<16)|
                          ((uint32_t)b.p[pos+6]<<8)|b.p[pos+7];
            if (ty == B_TRUN)
            {
                b.p[pos + 8] = 1;              /* version = 1 */
                break;
            }
            pos++;
        }
    }
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 2));
    TASK_CHECK(r.s[1].pts == (int64_t)100 + (int64_t)(int32_t)0xFFFFFF00u);
    TASK_CHECK(r.s[1].pts < (int64_t)r.s[1].dts);
    bb_free(&b);
    return 0;
}

static int case_pts_overflow_rejected(void)
{
    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0, 100) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE | TRUN_CTTS, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    t.has_tfdt = 1; t.tfdt_v1 = 1;
    t.tfdt = (uint64_t)INT64_MAX - 10;
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&b, 4));
    bb_free(&b);
    return 0;
}

static int case_timescale_per_track(void)
{
    bb b;
    rx r;
    spec_sample sv[1] = { mk_sample(3000, 3, 0, 0) };
    spec_sample sa[1] = { mk_sample(1024, 2, 0, 0) };
    traf_spec ts[2];
    layout_item lay[2];
    make_init(&b);
    ts[0] = one_traf(1, TRUN_DUR | TRUN_SIZE, sv, 1, 1);
    ts[1] = one_traf(2, TRUN_DUR | TRUN_SIZE, sa, 1, 1);
    lay[0].traf = 0; lay[0].trun = 0; lay[0].gap_before = 0;
    lay[1].traf = 1; lay[1].trun = 0; lay[1].gap_before = 0;
    build_frag(&b, ts, 2, lay, 2, 0, 1, 1);
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 11));
    TASK_CHECK(r.n == 2);
    TASK_CHECK(r.s[0].track_id == 1 && r.s[0].timescale == 90000);
    TASK_CHECK(r.s[1].track_id == 2 && r.s[1].timescale == 48000);
    bb_free(&b);
    return 0;
}

static int case_multi_trun_dts_chain(void)
{
    bb b;
    rx r;
    spec_sample s[3] = { mk_sample(10, 3, 0, 0), mk_sample(20, 3, 0, 0), mk_sample(30, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 3, 1);
    layout_item lay[2] = {{0, 0, 0}, {0, 1, 0}};
    make_init(&b);
    t.trun_count = 2;
    t.truns[1] = t.truns[0];
    t.truns[0].sample_count = 2;
    t.truns[1].sample_count = 1;
    t.truns[1].trun_flags &= ~TRUN_DATA_OFFSET;   /* continues run 0 */
    t.truns[1].samples[0] = s[2];
    build_frag(&b, &t, 1, lay, 2, 0, 1, 1);
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 1));
    TASK_CHECK(r.n == 3);
    TASK_CHECK(r.s[0].dts == 0 && r.s[1].dts == 10 && r.s[2].dts == 30);
    TASK_CHECK(r.s[2].duration == 30);
    TASK_CHECK(payload_matches(&r, 0, 0, 0, 0));
    TASK_CHECK(payload_matches(&r, 1, 0, 0, 1));
    TASK_CHECK(payload_matches(&r, 2, 0, 1, 0));
    bb_free(&b);
    return 0;
}

/* ====================================================================== */
/* stream group                                                           */
/* ====================================================================== */

static int case_aba_fragments(void)
{
    bb b;
    rx r;
    spec_sample sv[1] = { mk_sample(3000, 4, 0x02000000, 0) };
    spec_sample sa[1] = { mk_sample(1024, 2, 0, 0) };
    traf_spec tv = one_traf(1, TRUN_DUR | TRUN_SIZE | TRUN_FLAGS, sv, 1, 1);
    traf_spec ta = one_traf(2, TRUN_DUR | TRUN_SIZE, sa, 1, 1);
    layout_item layv = {0, 0, 0}, laya = {0, 0, 0};
    static const size_t chunks[] = {1, 2, 5, 13, 64, 0};
    unsigned ci;
    make_init(&b);
    build_frag(&b, &tv, 1, &layv, 1, 0, 1, 1);   /* A */
    build_frag(&b, &ta, 1, &laya, 1, 0, 1, 2);   /* B */
    build_frag(&b, &tv, 1, &layv, 1, 0, 1, 3);   /* A */
    for (ci = 0; ci < sizeof(chunks)/sizeof(chunks[0]); ci++)
    {
        r = rx_new();
        TASK_CHECK(run_ok(&b, &r, chunks[ci]));
        TASK_CHECK(r.n == 3);
        TASK_CHECK(r.s[0].track_id == 1 && r.s[1].track_id == 2 && r.s[2].track_id == 1);
        TASK_CHECK(r.s[0].dts == 0 && r.s[1].dts == 0 && r.s[2].dts == 3000);
    }
    bb_free(&b);
    return 0;
}

static int case_split_sample_and_header(void)
{
    bb b;
    rx r;
    spec_sample s[2] = { mk_sample(10, 5, 0, 0), mk_sample(10, 7, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 2, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 3));               /* splits inside headers/samples */
    TASK_CHECK(r.n == 2);
    TASK_CHECK(payload_matches(&r, 0, 0, 0, 0));
    TASK_CHECK(payload_matches(&r, 1, 0, 0, 1));
    bb_free(&b);
    return 0;
}

static int case_sparse_fragments(void)
{
    bb b;
    rx r;
    spec_sample sv[1] = { mk_sample(3000, 4, 0, 0) };
    spec_sample sa[1] = { mk_sample(1024, 2, 0, 0) };
    traf_spec tv = one_traf(1, TRUN_DUR | TRUN_SIZE, sv, 1, 1);
    traf_spec ta = one_traf(2, TRUN_DUR | TRUN_SIZE, sa, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    build_frag(&b, &tv, 1, &lay, 1, 0, 1, 1);   /* video only */
    build_frag(&b, &ta, 1, &lay, 1, 0, 1, 2);   /* audio only */
    build_frag(&b, &tv, 1, &lay, 1, 0, 1, 3);   /* video again */
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 1));
    TASK_CHECK(r.n == 3);
    TASK_CHECK(r.s[0].track_id == 1 && r.s[0].dts == 0);
    TASK_CHECK(r.s[1].track_id == 2 && r.s[1].dts == 0);
    TASK_CHECK(r.s[2].track_id == 1 && r.s[2].dts == 3000);
    bb_free(&b);
    return 0;
}

static int case_unknown_box_skipped(void)
{
    bb b;
    rx r;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    bb_u32(&b, 12);
    bb_u32(&b, FOURCC('f','r','e','e'));
    bb_u32(&b, 0xAABBCCDD);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    bb_u32(&b, 14);
    bb_u32(&b, FOURCC('x','x','x','x'));        /* unknown top-level box */
    bb_u32(&b, 1);
    bb_u16(&b, 0);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 2);
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 1));
    TASK_CHECK(r.n == 2);
    TASK_CHECK(r.s[1].dts == 10);
    bb_free(&b);
    return 0;
}

static int case_box64(void)
{
    bb b;
    rx r;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    build_frag(&b, &t, 1, &lay, 1, 1, 1, 1);    /* 64-bit mdat size */
    {
        /* locate the mdat and confirm the extended-size form */
        size_t pos = 0;
        int found64 = 0;
        while (pos + 8 <= b.n)
        {
            uint32_t ty = ((uint32_t)b.p[pos+4]<<24)|((uint32_t)b.p[pos+5]<<16)|
                          ((uint32_t)b.p[pos+6]<<8)|b.p[pos+7];
            uint32_t sz = ((uint32_t)b.p[pos]<<24)|((uint32_t)b.p[pos+1]<<16)|
                          ((uint32_t)b.p[pos+2]<<8)|b.p[pos+3];
            if (ty == B_MDAT) { TASK_CHECK(sz == 1); found64 = 1; break; }
            pos += sz;
        }
        TASK_CHECK(found64);
    }
    r = rx_new();
    TASK_CHECK(run_ok(&b, &r, 1));
    TASK_CHECK(r.n == 1 && r.s[0].size == 3);
    TASK_CHECK(payload_matches(&r, 0, 0, 0, 0));
    bb_free(&b);
    return 0;
}

static int case_oversized_single_feed(void)
{
    enum { FRAGS = 8, LIMIT = 1400 };
    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    rx r = rx_new();
    MP4D_stream_t *st;
    unsigned i;
    make_init(&b);
    for (i = 0; i < FRAGS; i++)
        build_frag(&b, &t, 1, &lay, 1, 0, 1, i + 1);
    TASK_CHECK(b.n > LIMIT);                /* whole stream exceeds the limit */
    st = MP4D_stream_open(LIMIT, rx_cb, &r);
    TASK_CHECK(st != NULL);
    /* deliver the entire file in one oversized feed call */
    TASK_CHECK(MP4D_stream_feed(st, b.p, b.n) == 0);
    TASK_CHECK(MP4D_stream_finish(st) == 0);
    TASK_CHECK(r.n == FRAGS);
    MP4D_stream_close(st);
    bb_free(&b);
    return 0;
}

static int case_real_pipe(void)
{
    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    int dp[2], done[2];
    pid_t pid;
    rx r = rx_new();
    MP4D_stream_t *st;
    size_t got = 0;
    make_init(&b);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(pipe(dp) == 0 && pipe(done) == 0);
    pid = fork();
    TASK_CHECK(pid >= 0);
    if (pid == 0)
    {
        char c;
        close(dp[0]);
        close(done[1]);
        {
            size_t w = 0;
            while (w < b.n)
            {
                ssize_t k = write(dp[1], b.p + w, b.n - w);
                if (k <= 0) _exit(3);
                w += (size_t)k;
            }
        }
        (void)read(done[0], &c, 1);             /* stay open until parent says so */
        _exit(0);
    }
    close(dp[1]);
    close(done[0]);
    st = MP4D_stream_open(ST_LIMIT, rx_cb, &r);
    TASK_CHECK(st != NULL);
    while (got < b.n)
    {
        unsigned char tmp[16];
        ssize_t k = read(dp[0], tmp, sizeof tmp);
        TASK_CHECK(k > 0);
        TASK_CHECK(MP4D_stream_feed(st, tmp, (size_t)k) == 0);
        got += (size_t)k;
    }
    TASK_CHECK(r.n == 1);                       /* delivered before EOF/close */
    (void)write(done[1], "x", 1);
    {
        int status;
        waitpid(pid, &status, 0);
        TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    TASK_CHECK(MP4D_stream_finish(st) == 0);
    MP4D_stream_close(st);
    close(dp[0]);
    close(done[1]);
    bb_free(&b);
    return 0;
}

/* ====================================================================== */
/* failure group                                                          */
/* ====================================================================== */

static int case_zero_and_tiny_box(void)
{
    bb b;
    make_init(&b);
    bb_u32(&b, 0);                              /* size 0: unsupported */
    bb_u32(&b, B_FTYP);
    TASK_CHECK(run_fails(&b, 2));
    bb_free(&b);

    make_init(&b);
    bb_u32(&b, 5);                              /* 2..7 invalid */
    bb_u32(&b, B_MOOF);
    bb_u8(&b, 0);
    TASK_CHECK(run_fails(&b, 2));
    bb_free(&b);
    return 0;
}

static int case_truncated_boxes(void)
{
    bb full, cut;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&full);
    build_frag(&full, &t, 1, &lay, 1, 0, 1, 1);

    /* half a box header */
    memset(&cut, 0, sizeof(cut));
    bb_raw(&cut, full.p, full.n - 3);
    TASK_CHECK(run_fails(&cut, 4));
    free(cut.p); cut.p = NULL; cut.n = cut.cap = 0;

    /* half a sample: drop one payload byte */
    bb_raw(&cut, full.p, full.n - 1);
    TASK_CHECK(run_fails(&cut, 4));
    free(cut.p); cut.p = NULL; cut.n = cut.cap = 0;

    /* moof with no mdat */
    {
        size_t pos = 0;
        while (pos + 8 <= full.n)
        {
            uint32_t ty = ((uint32_t)full.p[pos+4]<<24)|((uint32_t)full.p[pos+5]<<16)|
                          ((uint32_t)full.p[pos+6]<<8)|full.p[pos+7];
            uint32_t sz = ((uint32_t)full.p[pos]<<24)|((uint32_t)full.p[pos+1]<<16)|
                          ((uint32_t)full.p[pos+2]<<8)|full.p[pos+3];
            if (ty == B_MDAT)
            {
                cut.n = cut.cap = 0;
                cut.p = NULL;
                bb_raw(&cut, full.p, pos);
                break;
            }
            pos += sz;
        }
        TASK_CHECK(run_fails(&cut, 4));
    }
    bb_free(&cut);
    bb_free(&full);
    return 0;
}

static int case_half_sample_keeps_history(void)
{
    bb full, cut;
    rx r = rx_new();
    MP4D_stream_t *st;
    spec_sample s1[1] = { mk_sample(10, 3, 0, 0) };
    spec_sample s2[1] = { mk_sample(10, 4, 0, 0) };
    traf_spec t1 = one_traf(1, TRUN_DUR | TRUN_SIZE, s1, 1, 1);
    traf_spec t2 = one_traf(1, TRUN_DUR | TRUN_SIZE, s2, 1, 1);
    layout_item lay = {0, 0, 0};
    int rc;
    make_init(&full);
    build_frag(&full, &t1, 1, &lay, 1, 0, 1, 1);
    build_frag(&full, &t2, 1, &lay, 1, 0, 1, 2);
    memset(&cut, 0, sizeof(cut));
    bb_raw(&cut, full.p, full.n - 2);          /* truncate the second sample */
    st = MP4D_stream_open(ST_LIMIT, rx_cb, &r);
    rc = feed_chunks(st, &cut, 3);
    if (rc >= 0)
        rc = MP4D_stream_finish(st);
    TASK_CHECK(rc < 0);
    TASK_CHECK(r.n == 1);                       /* first sample stays delivered */
    MP4D_stream_close(st);
    free(cut.p);
    bb_free(&full);
    return 0;
}

static int case_bad_parent_boundary(void)
{
    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    {
        size_t pos = 0;
        while (pos + 8 <= b.n)
        {
            uint32_t ty = ((uint32_t)b.p[pos+4]<<24)|((uint32_t)b.p[pos+5]<<16)|
                          ((uint32_t)b.p[pos+6]<<8)|b.p[pos+7];
            if (ty == B_TRAF)
            {
                /* inflate the traf size beyond the moof */
                b.p[pos] = 0xFF; b.p[pos+1] = 0xFF;
                b.p[pos+2] = 0xFF; b.p[pos+3] = 0xFF;
                break;
            }
            pos++;
        }
    }
    TASK_CHECK(run_fails(&b, 5));
    bb_free(&b);
    return 0;
}

static int case_encryption_box_rejected(void)
{
    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    /* insert a 'senc' box right after the tfhd inside the traf, and grow the
       enclosing traf/moof sizes so all boundaries stay consistent */
    {
        size_t pos, insert_at = 0, traf_pos = 0, moof_pos = 0;
        int have_tfhd = 0;
        for (pos = 0; pos + 8 <= b.n; pos++)
        {
            uint32_t ty = ((uint32_t)b.p[pos+4]<<24)|((uint32_t)b.p[pos+5]<<16)|
                          ((uint32_t)b.p[pos+6]<<8)|b.p[pos+7];
            if (ty == B_MOOF) moof_pos = pos;
            else if (ty == B_TRAF) traf_pos = pos;
            else if (ty == B_TFHD) { insert_at = pos + 8 +
                  (((uint32_t)b.p[pos]<<24)|((uint32_t)b.p[pos+1]<<16)|
                   ((uint32_t)b.p[pos+2]<<8)|b.p[pos+3]) - 8; have_tfhd = 1; break; }
        }
        TASK_CHECK(have_tfhd && traf_pos != 0 && moof_pos != 0);
        {
            static const unsigned char senc[16] = {
                0,0,0,16, 's','e','n','c', 0,0,0,0, 0,0,0,0 };
            bb_reserve(&b, 16);
            memmove(b.p + insert_at + 16, b.p + insert_at, b.n - insert_at);
            memcpy(b.p + insert_at, senc, 16);
            b.n += 16;
            {
                unsigned k;
                for (k = 0; k < 2; k++)
                {
                    size_t bp = k ? moof_pos : traf_pos;
                    uint32_t v = ((uint32_t)b.p[bp]<<24)|((uint32_t)b.p[bp+1]<<16)|
                                 ((uint32_t)b.p[bp+2]<<8)|b.p[bp+3];
                    v += 16;
                    b.p[bp] = (unsigned char)(v>>24);
                    b.p[bp+1] = (unsigned char)(v>>16);
                    b.p[bp+2] = (unsigned char)(v>>8);
                    b.p[bp+3] = (unsigned char)v;
                }
            }
        }
    }
    TASK_CHECK(run_fails(&b, 6));
    bb_free(&b);
    return 0;
}

static int case_unknown_track(void)
{    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(99, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&b, 7));
    bb_free(&b);
    return 0;
}

static int case_desc_index_rejected(void)
{
    bb b1, b2;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};

    make_init(&b1);
    t.has_desc_index = 1; t.desc_index = 2;
    build_frag(&b1, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&b1, 4));

    make_init(&b2);
    patch_trex(&b2, 1, 2, UINT32_MAX, UINT32_MAX, UINT32_MAX);
    t.has_desc_index = 0;
    build_frag(&b2, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&b2, 4));
    bb_free(&b1);
    bb_free(&b2);
    return 0;
}

static int case_multiple_desc_rejected(void)
{
    bb b;
    make_init(&b);
    /* bump the stsd entry_count of the video track from 1 to 2 */
    {
        size_t pos;
        int patched = 0;
        for (pos = 0; pos + 16 <= b.n; pos++)
        {
            if (!memcmp(b.p + pos, "stsd", 4))
            {
                /* header(8) + version/flags(4), then entry_count */
                b.p[pos + 12] = 0; b.p[pos + 13] = 0;
                b.p[pos + 14] = 0; b.p[pos + 15] = 2;
                patched = 1;
                break;
            }
        }
        TASK_CHECK(patched);
    }
    TASK_CHECK(run_fails(&b, 4));
    bb_free(&b);
    return 0;
}

static int case_first_flags_conflict(void)
{
    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0x01000000, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE | TRUN_FLAGS | TRUN_FIRST_FLAGS, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    t.truns[0].has_first_flags = 1;
    t.truns[0].first_sample_flags = 0x02000000;
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&b, 6));
    bb_free(&b);
    return 0;
}

static int case_empty_trun(void)
{
    bb b;
    spec_sample s[1] = { mk_sample(10, 3, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    make_init(&b);
    t.truns[0].sample_count = 0;
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    TASK_CHECK(run_fails(&b, 4));
    bb_free(&b);
    return 0;
}

static int case_huge_box_size(void)
{
    bb b;
    make_init(&b);
    bb_u32(&b, 1);
    bb_u32(&b, B_MOOF);
    bb_u64(&b, 0xFFFFFFFFFFFFFFULL);          /* largesize beyond any input */
    TASK_CHECK(run_fails(&b, 8));
    bb_free(&b);
    return 0;
}

static int case_limit_init(void)
{
    bb b;
    make_init(&b);
    TASK_CHECK(run_fails_limit(&b, 64, 4));
    bb_free(&b);
    return 0;
}

static int case_limit_moof(void)
{
    enum { N = 64 };
    bb b;
    spec_sample s[N];
    traf_spec t;
    layout_item lay = {0, 0, 0};
    unsigned i;
    for (i = 0; i < N; i++)
        s[i] = mk_sample(10, 3, 0, 0);
    make_init(&b);
    t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, N, 1);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    /* init fits (about 1.1 KB); the derived run table for one moof needs more
       than this limit, so it must fail before any sample is delivered */
    TASK_CHECK(run_fails_limit(&b, 1500, 16));
    bb_free(&b);
    return 0;
}

static int case_limit_sample(void)
{
    bb b;
    spec_sample s[1] = { mk_sample(10, 4096, 0, 0) };
    traf_spec t = one_traf(1, TRUN_DUR | TRUN_SIZE, s, 1, 1);
    layout_item lay = {0, 0, 0};
    rx r = rx_new();
    MP4D_stream_t *st;
    int rc;
    make_init(&b);
    build_frag(&b, &t, 1, &lay, 1, 0, 1, 1);
    st = MP4D_stream_open(2048, rx_cb, &r);
    TASK_CHECK(st != NULL);
    rc = feed_chunks(st, &b, 32);
    if (rc >= 0)
        rc = MP4D_stream_finish(st);
    TASK_CHECK(rc < 0);
    TASK_CHECK(r.n == 0);                        /* rejected before delivery */
    MP4D_stream_close(st);
    bb_free(&b);
    return 0;
}

static int case_persistent_failure(void)
{
    bb b;
    MP4D_stream_t *st;
    rx r = rx_new();
    make_init(&b);
    bb_u32(&b, 0);
    bb_u32(&b, B_MDAT);
    st = MP4D_stream_open(ST_LIMIT, rx_cb, &r);
    TASK_CHECK(MP4D_stream_feed(st, b.p, b.n) < 0);
    TASK_CHECK(MP4D_stream_feed(st, b.p, 1) < 0);
    TASK_CHECK(MP4D_stream_feed(st, NULL, 0) < 0);
    TASK_CHECK(MP4D_stream_finish(st) < 0);
    MP4D_stream_close(st);                      /* still releasable */
    bb_free(&b);
    return 0;
}

static int case_no_ftyp(void)
{
    bb init, b;
    size_t i;
    make_init(&init);
    /* strip the leading ftyp box */
    {
        uint32_t sz = ((uint32_t)init.p[0]<<24)|((uint32_t)init.p[1]<<16)|
                      ((uint32_t)init.p[2]<<8)|init.p[3];
        memset(&b, 0, sizeof(b));
        bb_raw(&b, init.p + sz, init.n - sz);
    }
    TASK_CHECK(run_fails(&b, 5));
    for (i = 0; i < b.n; i++) (void)i;
    bb_free(&b);
    bb_free(&init);
    return 0;
}

/* ====================================================================== */
/* registration                                                           */
/* ====================================================================== */

#define T(name) #name, name

const struct task_case task_cases[] =
{
    { "defaults", T(case_open_contract) },
    { "defaults", T(case_muxer_file) },
    { "defaults", T(case_inheritance) },
    { "defaults", T(case_finish_contract) },
    { "defaults", T(case_callback_failure) },

    { "address", T(case_default_base_and_explicit) },
    { "address", T(case_negative_offset) },
    { "address", T(case_omitted_offset_continues) },
    { "address", T(case_address_order_and_gaps) },
    { "address", T(case_overlap_rejected) },
    { "address", T(case_mdat_bounds_rejected) },
    { "address", T(case_mdat_without_moof) },
    { "address", T(case_implicit_base_rejected) },

    { "timeline", T(case_tfdt_versions) },
    { "timeline", T(case_tfdt_omission_and_jump) },
    { "timeline", T(case_backward_tfdt_rejected) },
    { "timeline", T(case_composition_offsets) },
    { "timeline", T(case_pts_overflow_rejected) },
    { "timeline", T(case_timescale_per_track) },
    { "timeline", T(case_multi_trun_dts_chain) },

    { "stream", T(case_aba_fragments) },
    { "stream", T(case_split_sample_and_header) },
    { "stream", T(case_sparse_fragments) },
    { "stream", T(case_unknown_box_skipped) },
    { "stream", T(case_box64) },
    { "stream", T(case_oversized_single_feed) },
    { "stream", T(case_real_pipe) },

    { "failure", T(case_zero_and_tiny_box) },
    { "failure", T(case_truncated_boxes) },
    { "failure", T(case_half_sample_keeps_history) },
    { "failure", T(case_bad_parent_boundary) },
    { "failure", T(case_unknown_track) },
    { "failure", T(case_encryption_box_rejected) },
    { "failure", T(case_desc_index_rejected) },
    { "failure", T(case_multiple_desc_rejected) },
    { "failure", T(case_first_flags_conflict) },
    { "failure", T(case_empty_trun) },
    { "failure", T(case_huge_box_size) },
    { "failure", T(case_limit_init) },
    { "failure", T(case_limit_moof) },
    { "failure", T(case_limit_sample) },
    { "failure", T(case_persistent_failure) },
    { "failure", T(case_no_ftyp) },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
