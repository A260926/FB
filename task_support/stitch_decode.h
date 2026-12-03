/*
 * Shared h264bsd driving helpers for FLVMeta stitch verification.
 *
 * decode_flv.c (the standalone fixture decoder) and task_tests/stitch.c
 * (the task test suite) both use these routines. Everything here is test
 * support: none of it performs or knows about FLV stitching.
 *
 *   sd_load_file           parse an FLV into tags + configuration NAL units
 *   sd_visible_reference   decode one normal FLV, cropped visible hashes
 *   sd_boundary_decode     decode a stitched FLV in one h264bsd context,
 *                          flushing and draining at the segment boundaries
 */
#ifndef STITCH_DECODE_H
#define STITCH_DECODE_H

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "../vendor/h264bsd/src/h264bsd_decoder.h"

#define SD_MAX_TAGS 4096
#define SD_MAX_BOUNDARIES 64
#define SD_ES_CAP (32u * 1024u * 1024u)

typedef struct sd_media_tag {
    unsigned dts;
    unsigned char *data;   /* per-tag Annex-B NAL stream */
    size_t size;
    int is_idr;
} sd_media_tag;

typedef struct sd_file {
    unsigned char *es;     /* configuration record Annex-B stream */
    size_t es_used;
    sd_media_tag tags[SD_MAX_TAGS];
    unsigned tag_count;
    unsigned header_count;
    unsigned nal_len_size;
} sd_file;

static void sd_es_nal(sd_file *s, const unsigned char *p, unsigned n) {
    assert(s->es_used + 4 + n < SD_ES_CAP);
    s->es[s->es_used++] = 0; s->es[s->es_used++] = 0;
    s->es[s->es_used++] = 0; s->es[s->es_used++] = 1;
    memcpy(s->es + s->es_used, p, n);
    s->es_used += n;
}

static unsigned sd_be(const unsigned char *p, unsigned n) {
    unsigned v = 0;
    while (n--) v = (v << 8) | *p++;
    return v;
}

static void sd_append_startcode(unsigned char **buf, size_t *used,
                                size_t *cap, const unsigned char *p,
                                unsigned n) {
    if (*used + 4 + n > *cap) {
        *cap = (*used + 4 + n) * 2;
        *buf = (unsigned char *)realloc(*buf, *cap);
        assert(*buf != NULL);
    }
    (*buf)[(*used)++] = 0; (*buf)[(*used)++] = 0;
    (*buf)[(*used)++] = 0; (*buf)[(*used)++] = 1;
    memcpy(*buf + *used, p, n);
    *used += n;
}

static sd_file *sd_load_file(const char *name) {
    FILE *f = fopen(name, "rb");
    unsigned char head[13], tag[11], *body, prev[4];
    sd_file *s;

    if (f == NULL) return NULL;
    s = (sd_file *)calloc(1, sizeof(*s));
    assert(s != NULL);
    s->es = (unsigned char *)malloc(SD_ES_CAP);
    assert(s->es != NULL);

    if (fread(head, 1, 13, f) != 13 || memcmp(head, "FLV", 3) != 0) {
        fclose(f); return NULL;
    }

    body = NULL;
    while (fread(tag, 1, 11, f) == 11) {
        unsigned n = sd_be(tag + 1, 3), pos, i, k, kind;
        body = (unsigned char *)realloc(body, (size_t)n + 1);
        assert(body != NULL);
        if (fread(body, 1, n, f) != n || fread(prev, 1, 4, f) != 4
            || sd_be(prev, 4) != n + 11) {
            fclose(f); return NULL;
        }
        if (tag[0] != 9 || n < 5 || (body[0] & 15) != 7) continue;
        kind = body[1];

        if (kind == 0) {
            unsigned count;
            if (body[5] != 1) { fclose(f); return NULL; }
            s->nal_len_size = (body[9] & 3) + 1;
            s->header_count++;
            pos = 11;
            count = body[10] & 31;
            for (i = 0; i < count; i++) {
                k = sd_be(body + pos, 2); pos += 2;
                if (k == 0 || pos + k > n) { fclose(f); return NULL; }
                sd_es_nal(s, body + pos, k);
                pos += k;
            }
            if (pos >= n) { fclose(f); return NULL; }
            count = body[pos++];
            for (i = 0; i < count; i++) {
                k = sd_be(body + pos, 2); pos += 2;
                if (k == 0 || pos + k > n) { fclose(f); return NULL; }
                sd_es_nal(s, body + pos, k);
                pos += k;
            }
        } else if (kind == 1) {
            unsigned char *mbuf = NULL;
            size_t mused = 0, mcap = 0;
            int is_idr = 0;
            pos = 5;
            while (pos < n) {
                unsigned L;
                if (pos + s->nal_len_size > n) { fclose(f); return NULL; }
                if (s->nal_len_size == 1) L = body[pos];
                else if (s->nal_len_size == 2) L = sd_be(body + pos, 2);
                else L = sd_be(body + pos, 4);
                pos += s->nal_len_size;
                if (L == 0 || pos + L > n) { fclose(f); return NULL; }
                if ((body[pos] & 31) == 5) is_idr = 1;
                sd_append_startcode(&mbuf, &mused, &mcap, body + pos, L);
                pos += L;
            }
            if (pos != n || s->tag_count >= SD_MAX_TAGS) { fclose(f); return NULL; }
            s->tags[s->tag_count].dts = sd_be(tag + 4, 3)
                                      | ((unsigned)tag[7] << 24);
            s->tags[s->tag_count].data = mbuf;
            s->tags[s->tag_count].size = mused;
            s->tags[s->tag_count].is_idr = is_idr;
            s->tag_count++;
        }
        /* packet type 2 (end of sequence) carries no data we need */
    }
    free(body);
    fclose(f);
    return s;
}

static void sd_free(sd_file *s) {
    unsigned i;
    if (s == NULL) return;
    for (i = 0; i < s->tag_count; i++) free(s->tags[i].data);
    free(s->es);
    free(s);
}

static uint64_t sd_fnv(uint64_t h, unsigned char v) {
    return (h ^ v) * 1099511628211ULL;
}

/* FNV-1a over the cropped visible rectangle of a decoded picture */
static uint64_t sd_visible_hash(storage_t *d, const unsigned char *p) {
    u32 crop_flag, left, cw, top, ch;
    u32 stride = h264bsdPicWidth(d) * 16;
    u32 height = h264bsdPicHeight(d) * 16;
    uint64_t h = 1469598103934665603ULL;
    u32 y, x;

    h264bsdCroppingParams(d, &crop_flag, &left, &cw, &top, &ch);
    if (!crop_flag) { left = 0; top = 0; cw = stride; ch = height; }
    for (y = 0; y < ch; y++)
        for (x = 0; x < cw; x++)
            h = sd_fnv(h, p[(top + y) * stride + left + x]);
    {
        u32 cstride = stride / 2, cl = left / 2, ct = top / 2;
        u32 cwv = cw / 2, chv = ch / 2;
        const unsigned char *cb = p + (size_t)stride * height;
        const unsigned char *cr = cb + (size_t)cstride * (height / 2);
        for (y = 0; y < chv; y++)
            for (x = 0; x < cwv; x++) {
                h = sd_fnv(h, cb[(ct + y) * cstride + cl + x]);
                h = sd_fnv(h, cr[(ct + y) * cstride + cl + x]);
            }
    }
    return h;
}

/* drain every picture available from the DPB, recording visible hashes */
static unsigned sd_drain(storage_t *d, uint64_t *hashes, unsigned max,
                         unsigned *coded_w, unsigned *coded_h) {
    unsigned count = 0;
    u32 id, is_idr, errors;
    unsigned char *p;
    while ((p = h264bsdNextOutputPicture(d, &id, &is_idr, &errors)) != NULL) {
        assert(errors == 0 && count < max);
        hashes[count] = sd_visible_hash(d, p);
        if (coded_w) *coded_w = h264bsdPicWidth(d) * 16;
        if (coded_h) *coded_h = h264bsdPicHeight(d) * 16;
        count++;
    }
    return count;
}

static void sd_feed(storage_t *d, const unsigned char *buf, size_t len,
                    uint64_t *hashes, unsigned max, unsigned *n) {
    size_t pos = 0;
    unsigned stalls = 0;
    while (pos < len) {
        u32 read = 0, status = h264bsdDecode(d, (u8 *)(buf + pos),
                                             (u32)(len - pos), 0, &read);
        assert(status <= H264BSD_HDRS_RDY && read <= len - pos);
        *n += sd_drain(d, hashes + *n, max - *n, NULL, NULL);
        if (read == 0) { if (++stalls > 4) assert(0); continue; }
        stalls = 0;
        pos += read;
    }
}

/*
 * Decode a single normal FLV in one context; returns the number of pictures
 * and fills hashes[] with their cropped visible hashes.
 */
static unsigned sd_visible_reference(const char *path, uint64_t *hashes,
                                     unsigned max) {
    sd_file *s = sd_load_file(path);
    storage_t d;
    unsigned n = 0, i;
    assert(s != NULL && s->header_count > 0 && s->tag_count > 0);
    assert(h264bsdInit(&d, 0) == 0);
    sd_feed(&d, s->es, s->es_used, hashes, max, &n);
    for (i = 0; i < s->tag_count; i++)
        sd_feed(&d, s->tags[i].data, s->tags[i].size, hashes, max, &n);
    h264bsdFlushBuffer(&d);
    n += sd_drain(&d, hashes + n, max - n, NULL, NULL);
    h264bsdShutdown(&d);
    sd_free(s);
    return n;
}

/*
 * Decode a stitched FLV with exactly one h264bsd context and one
 * configuration record. Before the first IDR tag at each boundary DTS the
 * DPB is flushed and fully drained while the old SPS is still active;
 * feeding never crosses a boundary before that drain.
 */
static unsigned sd_boundary_decode(const char *path,
                                   const unsigned *boundaries,
                                   unsigned boundary_count,
                                   uint64_t *hashes, unsigned max,
                                   unsigned *flush_count) {
    sd_file *s = sd_load_file(path);
    storage_t d;
    unsigned n = 0, t, next_b = 0, flushes = 0;
    assert(s != NULL && s->header_count == 1 && s->tag_count > 0);
    assert(h264bsdInit(&d, 0) == 0);

    /* merged AVCDecoderConfigurationRecord enters the context exactly once */
    sd_feed(&d, s->es, s->es_used, hashes, max, &n);

    for (t = 0; t < s->tag_count; t++) {
        while (next_b < boundary_count && s->tags[t].is_idr
               && s->tags[t].dts >= boundaries[next_b]) {
            h264bsdFlushBuffer(&d);
            n += sd_drain(&d, hashes + n, max - n, NULL, NULL);
            flushes++;
            next_b++;
        }
        sd_feed(&d, s->tags[t].data, s->tags[t].size, hashes, max, &n);
    }
    h264bsdFlushBuffer(&d);
    n += sd_drain(&d, hashes + n, max - n, NULL, NULL);
    h264bsdShutdown(&d);
    if (flush_count) *flush_count = flushes;
    sd_free(s);
    return n;
}

#endif /* STITCH_DECODE_H */
