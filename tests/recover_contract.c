/*
 * tests/recover_contract.c
 *
 * Contract regression suite for tta_recover().
 *
 * Registered through task_support/check.h as the three groups required by
 * task_support/run.sh target:
 *   boundaries - independent bit-written Rice/CRC frames, padding, long
 *                unary, short tail, tight EOF, header geometry/CRC
 *   recovery   - real encoder material with one internal frame replaced by
 *                different-length bad bytes (and corrupt/fake seek tables),
 *                the "first candidate solves one frame but cannot close the
 *                suffix" counterexample, first/last frame damage, no-path
 *                and the test-only frame probe double for ambiguity
 *   limits     - argument validation, scan window edges, exact budget use,
 *                budget exhaustion after a candidate was found, atomic
 *                failure (no output/report touch) and retry
 *
 * The file defines task_cases/task_case_count and no main(); the driver in
 * task_support/driver.c provides main() and the TASK_CHECK harness.
 */

#include "task_support/check.h"
#include "tta_recover.h"
#include "tta_recover_internal.h"
#include "fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ================================================================== */
/* small utilities                                                      */
/* ================================================================== */

static uint32_t tc_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Independent standard CRC32 (stored TTA value = xorout). */
static uint32_t tc_crc32(const uint8_t *p, size_t n)
{
    static uint32_t tab[256];
    static int init = 0;
    uint32_t c = 0xffffffffu;
    size_t i;
    if (!init) {
        uint32_t j, k;
        for (j = 0; j < 256; ++j) {
            uint32_t v = j;
            for (k = 0; k < 8; ++k)
                v = (v & 1u) ? (0xedb88320u ^ (v >> 1)) : (v >> 1);
            tab[j] = v;
        }
        init = 1;
    }
    for (i = 0; i < n; ++i)
        c = tab[(c ^ p[i]) & 0xffu] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

static uint8_t *tc_read_all(FILE *f, long *out_size)
{
    long sz;
    uint8_t *b;
    if (fseek(f, 0, SEEK_END) != 0) return NULL;
    sz = ftell(f);
    if (sz < 0) return NULL;
    rewind(f);
    b = (uint8_t *)malloc((size_t)(sz > 0 ? sz : 1));
    if (!b) return NULL;
    if (sz > 0 && fread(b, 1, (size_t)sz, f) != (size_t)sz) {
        free(b);
        return NULL;
    }
    if (out_size) *out_size = sz;
    return b;
}

static int tc_file_matches_buffer(FILE *f, const uint8_t *buf, size_t n)
{
    uint8_t *tmp;
    size_t r;
    if (fseek(f, 0, SEEK_SET) != 0) return 1;
    tmp = (uint8_t *)malloc(n ? n : 1);
    if (!tmp) return 2;
    r = n ? fread(tmp, 1, n, f) : 0;
    if (r != n || memcmp(tmp, buf, n) != 0) {
        free(tmp);
        return 3;
    }
    free(tmp);
    return 0;
}

/* ================================================================== */
/* Independent TTA frame writer (LSB-first Rice packing + CRC)          */
/* ================================================================== */

struct tc_bitw {
    uint8_t *buf;
    size_t cap, len;
    uint32_t cache;
    unsigned nbits;
};

static void tc_bw_byte(struct tc_bitw *w, uint8_t b)
{
    if (w->len < w->cap)
        w->buf[w->len++] = b;
}

static void tc_bw_drain(struct tc_bitw *w)
{
    while (w->nbits >= 8) {
        tc_bw_byte(w, (uint8_t)w->cache);
        w->cache >>= 8;
        w->nbits -= 8;
    }
}

static void tc_bw_flush(struct tc_bitw *w)
{
    while (w->nbits != 0) {
        tc_bw_byte(w, (uint8_t)w->cache);
        w->cache >>= 8;
        w->nbits = (w->nbits > 8) ? (w->nbits - 8) : 0;
    }
}

static uint32_t tc_bit_shift32(uint32_t i)
{
    return (i >= 32) ? 0x80000000u : (1u << i);
}

static uint32_t tc_shift16(uint32_t k)
{
    return tc_bit_shift32(k + 4);
}

struct tc_rice {
    uint32_t k0, k1, sum0, sum1;
};

static void tc_rice_init(struct tc_rice *r)
{
    r->k0 = 10;
    r->k1 = 10;
    r->sum0 = tc_shift16(10);
    r->sum1 = tc_shift16(10);
}

/* Faithful independent re-implementation of the TTA Rice symbol packing. */
static void tc_wr_symbol(struct tc_bitw *w, struct tc_rice *r, int32_t x)
{
    uint32_t outval = (x > 0) ? (uint32_t)((x << 1) - 1)
                             : (uint32_t)((-x) << 1);
    uint32_t k = r->k0;
    uint32_t unary;

    r->sum0 += outval - (r->sum0 >> 4);
    if (r->k0 > 0 && r->sum0 < tc_shift16(r->k0))
        r->k0--;
    else if (r->sum0 > tc_shift16(r->k0 + 1u))
        r->k0++;

    if (outval >= tc_bit_shift32(k)) {
        outval -= tc_bit_shift32(k);
        k = r->k1;
        r->sum1 += outval - (r->sum1 >> 4);
        if (r->k1 > 0 && r->sum1 < tc_shift16(r->k1))
            r->k1--;
        else if (r->sum1 > tc_shift16(r->k1 + 1u))
            r->k1++;
        unary = 1u + (outval >> k);
    } else {
        unary = 0;
    }

    do {
        tc_bw_drain(w);
        if (unary > 23u) {
            w->cache |= 0x007fffffu << w->nbits; /* 23 one bits */
            w->nbits += 23;
            unary -= 23;
        } else {
            uint32_t ones = unary ? ((1u << unary) - 1u) : 0u;
            w->cache |= ones << w->nbits;
            w->nbits += unary + 1u; /* + implicit terminating zero */
            unary = 0;
        }
    } while (unary != 0);

    tc_bw_drain(w);
    if (k != 0) {
        uint32_t mask = (k >= 32) ? 0xffffffffu : ((1u << k) - 1u);
        w->cache |= (outval & mask) << w->nbits;
        w->nbits += k;
    }
}

/*
 * Build one complete mono frame blob: nsym Rice symbols (vals NULL means
 * all-zero residuals), zero padding, then the LE CRC32.  Returns a malloc'd
 * buffer; *out_len is the total blob size and *ent_len the entropy bytes
 * before the CRC.
 */
static uint8_t *tc_build_frame(uint32_t nsym, const int32_t *vals,
                               size_t *out_len, size_t *ent_len)
{
    size_t cap = (size_t)nsym * 64u + 256u;
    uint8_t *buf = (uint8_t *)malloc(cap + 4u);
    struct tc_bitw w;
    struct tc_rice r;
    uint32_t crc;
    uint32_t i;
    size_t e;
    if (!buf) return NULL;
    w.buf = buf; w.cap = cap; w.len = 0; w.cache = 0; w.nbits = 0;
    tc_rice_init(&r);
    for (i = 0; i < nsym; ++i)
        tc_wr_symbol(&w, &r, vals ? vals[i] : 0);
    tc_bw_flush(&w);
    e = w.len;
    crc = tc_crc32(buf, e);
    buf[e + 0] = (uint8_t)crc;
    buf[e + 1] = (uint8_t)(crc >> 8);
    buf[e + 2] = (uint8_t)(crc >> 16);
    buf[e + 3] = (uint8_t)(crc >> 24);
    if (ent_len) *ent_len = e;
    if (out_len) *out_len = e + 4u;
    return buf;
}

/* ================================================================== */
/* Real-encoder fixture material                                        */
/* ================================================================== */

struct tc_real {
    FILE *f;
    uint8_t *buf;
    long size;
    uint8_t *raw;
    uint32_t rawbytes;
    unsigned rate, nch, bps;
    uint32_t F, std_samples, last_samples;
    uint64_t body_off;
    uint32_t len[8];
    uint64_t start[8];
};

static int tc_make_real(unsigned rate, unsigned samples, unsigned nch,
                        unsigned bps, struct tc_real *r)
{
    uint32_t rem, i;
    memset(r, 0, sizeof(*r));
    r->rate = rate; r->nch = nch; r->bps = bps;
    r->f = tmpfile();
    if (!r->f) return 1;
    if (fixture_write(r->f, rate, samples, nch, bps, &r->raw, &r->rawbytes) != 0)
        return 2;
    fflush(r->f);
    r->buf = tc_read_all(r->f, &r->size);
    if (!r->buf) return 3;
    r->std_samples = (uint32_t)((uint64_t)rate * 256u / 245u);
    rem = (uint32_t)samples % r->std_samples;
    r->last_samples = rem ? rem : r->std_samples;
    r->F = (uint32_t)samples / r->std_samples + (rem ? 1u : 0u);
    r->body_off = 22u + (uint64_t)(r->F + 1u) * 4u;
    {
        uint64_t off = r->body_off;
        for (i = 0; i < r->F && i < 8; ++i) {
            r->len[i] = tc_rd32(r->buf + 22 + i * 4);
            r->start[i] = off;
            off += r->len[i];
        }
    }
    return 0;
}

static void tc_real_free(struct tc_real *r)
{
    if (!r) return;
    free(r->buf);
    free(r->raw);
    if (r->f) fclose(r->f);
}

/* Expected raw PCM with source frame lost_k zeroed (UINT32_MAX = clean). */
static uint8_t *tc_expected_pcm(const struct tc_real *r, uint32_t lost_k)
{
    uint8_t *e = (uint8_t *)malloc(r->rawbytes ? r->rawbytes : 1);
    uint32_t depth = r->bps / 8u;
    if (!e) return NULL;
    memcpy(e, r->raw, r->rawbytes);
    if (lost_k != UINT32_MAX) {
        uint64_t frame_samples = (lost_k == r->F - 1u)
                                ? r->last_samples : r->std_samples;
        uint64_t off = (uint64_t)lost_k * r->std_samples * r->nch * depth;
        uint64_t len = frame_samples * r->nch * depth;
        memset(e + off, 0, (size_t)len);
    }
    return e;
}

static int tc_check_output_bytes(FILE *out, const uint8_t *expected,
                                uint32_t expected_bytes)
{
    long sz;
    uint8_t *got;
    int rc;
    fflush(out);
    if (fseek(out, 0, SEEK_END) != 0) return 1;
    sz = ftell(out);
    rewind(out);
    if ((uint32_t)sz != expected_bytes) {
        fprintf(stderr, "[tc] output size %ld != expected %u\n", sz, expected_bytes);
        return 2;
    }
    got = (uint8_t *)malloc(expected_bytes ? expected_bytes : 1);
    if (!got) return 3;
    if (expected_bytes && fread(got, 1, expected_bytes, out) != expected_bytes) {
        free(got);
        return 4;
    }
    rc = memcmp(got, expected, expected_bytes) != 0;
    if (rc) {
        uint32_t i;
        for (i = 0; i < expected_bytes; ++i) {
            if (got[i] != expected[i]) {
                fprintf(stderr, "[tc] PCM byte %u got %02x expected %02x\n",
                        i, got[i], expected[i]);
                break;
            }
        }
    }
    free(got);
    return rc ? 5 : 0;
}

/* Pointwise int16 check of the canonical demo waveform. */
static int tc_check_demo_wave(FILE *out, unsigned samples, int middle_silent)
{
    unsigned i;
    fflush(out);
    rewind(out);
    for (i = 0; i < samples; ++i) {
        int lo = fgetc(out), hi = fgetc(out);
        int16_t got;
        int expected;
        if (lo < 0 || hi < 0) return 1;
        got = (int16_t)((unsigned)lo | ((unsigned)hi << 8));
        expected = (middle_silent && i >= 8359u && i < 16718u)
                 ? 0 : (int)((i * 71u) % 6000u) - 3000;
        if (got != expected) {
            fprintf(stderr, "[tc] wave sample %u got %d expected %d\n",
                    i, (int)got, expected);
            return 2;
        }
    }
    if (fgetc(out) != EOF) return 3;
    return 0;
}

static void tc_sentinel_report(struct tta_recover_report *r)
{
    memset(r, 0x5a, sizeof(*r));
}

static int tc_report_is_sentinel(const struct tta_recover_report *r)
{
    struct tta_recover_report s;
    memset(&s, 0x5a, sizeof(s));
    return memcmp(r, &s, sizeof(s)) == 0;
}

static int tc_output_is_empty(FILE *out)
{
    fflush(out);
    return ftell(out) == 0;
}

/* ------------------------------------------------------------------ */
/* Damaged-file builders                                                */
/* ------------------------------------------------------------------ */

struct tc_dam {
    FILE *in;
    uint8_t *buf;
    long size;
    uint64_t b;       /* first failed frame start */
    uint64_t cstar;   /* true next-frame candidate start */
    uint64_t bad_len; /* cstar - b */
};

static void tc_dam_free(struct tc_dam *d)
{
    if (!d) return;
    free(d->buf);
    if (d->in) fclose(d->in);
    memset(d, 0, sizeof(*d));
}

/* Overwrite the seek-table region with deterministic fake bytes. */
static void tc_trash_table(uint8_t *buf, const struct tc_real *r, uint8_t seed)
{
    uint32_t i;
    for (i = 0; i < (r->F + 1u) * 4u; ++i)
        buf[22 + i] = (uint8_t)(0x33u ^ (i * 17u) ^ seed);
}

/* Replace source frame k with D non-empty bad bytes (different length). */
static int tc_build_replace(struct tc_real *r, uint32_t k, uint64_t D,
                            uint8_t seed, struct tc_dam *d)
{
    uint64_t suffix_off = r->start[k] + r->len[k];
    long newsz;
    uint64_t i;
    memset(d, 0, sizeof(*d));
    d->b = r->start[k];
    d->bad_len = D;
    d->cstar = d->b + D;
    newsz = (long)d->b + (long)D + (r->size - (long)suffix_off);
    if (newsz <= 0) return 1;
    d->size = newsz;
    d->buf = (uint8_t *)malloc((size_t)newsz);
    if (!d->buf) return 2;
    memcpy(d->buf, r->buf, (size_t)d->b);
    tc_trash_table(d->buf, r, seed);
    for (i = 0; i < D; ++i)
        d->buf[d->b + i] = (uint8_t)(seed + (i * 31u) % 211u);
    memcpy(d->buf + d->b + D, r->buf + suffix_off,
           (size_t)(r->size - (long)suffix_off));
    d->in = tmpfile();
    if (!d->in) return 3;
    if (fwrite(d->buf, 1, (size_t)newsz, d->in) != (size_t)newsz) return 4;
    fflush(d->in);
    rewind(d->in);
    return 0;
}

/* In-place damage: flip one CRC byte of frame k and trash the table. */
static int tc_build_crcdamage(struct tc_real *r, uint32_t k,
                             uint8_t flip_seed, struct tc_dam *d)
{
    uint64_t crc_pos = r->start[k] + r->len[k] - 4u;
    memset(d, 0, sizeof(*d));
    d->b = r->start[k];
    d->bad_len = r->len[k];
    d->cstar = r->start[k] + r->len[k];
    d->size = r->size;
    d->buf = (uint8_t *)malloc((size_t)r->size);
    if (!d->buf) return 2;
    memcpy(d->buf, r->buf, (size_t)r->size);
    d->buf[crc_pos] ^= (uint8_t)(0xffu ^ flip_seed);
    tc_trash_table(d->buf, r, 0xa5);
    d->in = tmpfile();
    if (!d->in) return 3;
    if (fwrite(d->buf, 1, (size_t)r->size, d->in) != (size_t)r->size) return 4;
    fflush(d->in);
    rewind(d->in);
    return 0;
}

/* Trash only the table, keep every frame intact (clean stream). */
static int tc_build_tabletrash(struct tc_real *r, struct tc_dam *d)
{
    memset(d, 0, sizeof(*d));
    d->size = r->size;
    d->buf = (uint8_t *)malloc((size_t)r->size);
    if (!d->buf) return 2;
    memcpy(d->buf, r->buf, (size_t)r->size);
    tc_trash_table(d->buf, r, 0x5a);
    d->in = tmpfile();
    if (!d->in) return 3;
    fwrite(d->buf, 1, (size_t)r->size, d->in);
    fflush(d->in);
    rewind(d->in);
    return 0;
}

static FILE *tc_new_output(void)
{
    return tmpfile();
}

/* ================================================================== */
/* BOUNDARIES group                                                     */
/* ================================================================== */

static int case_boundaries_synthetic_basic(void)
{
    static const int32_t vals[4] = {0, 1, -1, 200};
    size_t blen = 0, elen = 0;
    uint8_t *blob = tc_build_frame(4, vals, &blen, &elen);
    FILE *f;
    struct tr_geom g;
    struct tr_probe_result pr;
    uint64_t work = 0;
    int rc;
    TASK_CHECK(blob != NULL);
    f = tmpfile();
    TASK_CHECK(f != NULL);
    TASK_CHECK(fwrite(blob, 1, blen, f) == blen);
    rewind(f);
    memset(&g, 0, sizeof(g));
    g.nch = 1;
    memset(&pr, 0, sizeof(pr));
    rc = tr_real_probe_frame(NULL, f, &g, 0, 0, 4, &work, UINT64_MAX, &pr);
    TASK_CHECK(rc == TR_PROBE_VALID);
    TASK_CHECK(pr.valid == 1);
    TASK_CHECK(pr.frame_bytes == blen);
    TASK_CHECK(pr.next_off == blen);
    /* work = 8 entropy bits/byte + 32 CRC bits + one unit per symbol */
    TASK_CHECK(work == 8ull * elen + 32ull + 4ull);

    /* Same frame at a nonzero start behind prefix bytes. */
    {
        uint8_t prefix[10];
        uint64_t work2 = 0;
        size_t i;
        for (i = 0; i < sizeof(prefix); ++i) prefix[i] = (uint8_t)(0xee + i);
        fclose(f);
        f = tmpfile();
        TASK_CHECK(f != NULL);
        TASK_CHECK(fwrite(prefix, 1, sizeof(prefix), f) == sizeof(prefix));
        TASK_CHECK(fwrite(blob, 1, blen, f) == blen);
        fflush(f);
        memset(&pr, 0, sizeof(pr));
        rc = tr_real_probe_frame(NULL, f, &g, 0, 10, 4, &work2, UINT64_MAX, &pr);
        TASK_CHECK(rc == TR_PROBE_VALID);
        TASK_CHECK(pr.valid == 1);
        TASK_CHECK(pr.next_off == 10 + blen);
        TASK_CHECK(work2 == 8ull * elen + 32ull + 4ull);
    }
    fclose(f);
    free(blob);
    return 0;
}

static int case_boundaries_padding_and_crc(void)
{
    /* One zero residual with k0=10: 11 zero payload bits -> two entropy
     * bytes [00 00] with 5 high zero-padding bits in the last byte. */
    size_t blen = 0, elen = 0;
    uint8_t *blob = tc_build_frame(1, NULL, &blen, &elen);
    FILE *f;
    struct tr_geom g;
    struct tr_probe_result pr;
    uint64_t work = 0;
    int rc;
    TASK_CHECK(blob != NULL);
    TASK_CHECK(elen == 2 && blen == 6);
    TASK_CHECK(blob[0] == 0x00 && blob[1] == 0x00);

    f = tmpfile();
    TASK_CHECK(f != NULL);
    TASK_CHECK(fwrite(blob, 1, blen, f) == blen);
    rewind(f);
    memset(&g, 0, sizeof(g));
    g.nch = 1;
    memset(&pr, 0, sizeof(pr));
    rc = tr_real_probe_frame(NULL, f, &g, 0, 0, 1, &work, UINT64_MAX, &pr);
    TASK_CHECK(rc == TR_PROBE_VALID && pr.valid);
    TASK_CHECK(work == 8ull * 2 + 32ull + 1ull); /* 49 */

    /* Corrupt a high padding bit but recompute the frame CRC: the padding
     * check (not the CRC) must reject it. */
    blob[1] |= 0x80u;
    {
        uint32_t crc = tc_crc32(blob, elen);
        blob[elen + 0] = (uint8_t)crc;
        blob[elen + 1] = (uint8_t)(crc >> 8);
        blob[elen + 2] = (uint8_t)(crc >> 16);
        blob[elen + 3] = (uint8_t)(crc >> 24);
    }
    rewind(f);
    fclose(f);
    f = tmpfile();
    TASK_CHECK(f != NULL);
    TASK_CHECK(fwrite(blob, 1, blen, f) == blen);
    rewind(f);
    memset(&pr, 0, sizeof(pr));
    rc = tr_real_probe_frame(NULL, f, &g, 0, 0, 1, &work, UINT64_MAX, &pr);
    TASK_CHECK(rc == TR_PROBE_INVALID);
    TASK_CHECK(pr.reason == TR_REASON_PADDING);
    fclose(f);

    /* Corrupt a CRC byte without fixing anything: CRC rejection. */
    {
        uint8_t *good = tc_build_frame(2, NULL, &blen, &elen);
        TASK_CHECK(good != NULL);
        good[elen + 0] ^= 0x01u;
        f = tmpfile();
        TASK_CHECK(f != NULL);
        TASK_CHECK(fwrite(good, 1, blen, f) == blen);
        rewind(f);
        memset(&pr, 0, sizeof(pr));
        work = 0;
        rc = tr_real_probe_frame(NULL, f, &g, 0, 0, 2, &work, UINT64_MAX, &pr);
        TASK_CHECK(rc == TR_PROBE_INVALID);
        TASK_CHECK(pr.reason == TR_REASON_CRC);
        fclose(f);
        free(good);
    }
    free(blob);
    return 0;
}

static int case_boundaries_long_unary(void)
{
    int32_t big = 200000; /* ENC -> ~390 unary ones at k1=10 */
    size_t blen = 0, elen = 0;
    uint8_t *blob = tc_build_frame(1, &big, &blen, &elen);
    FILE *f;
    struct tr_geom g;
    struct tr_probe_result pr;
    uint64_t work = 0;
    int rc, saw_ff = 0;
    size_t i;
    TASK_CHECK(blob != NULL);
    for (i = 0; i < elen; ++i)
        if (blob[i] == 0xff) saw_ff = 1;
    TASK_CHECK(saw_ff); /* the long run really spans 0xff bytes */
    f = tmpfile();
    TASK_CHECK(f != NULL);
    TASK_CHECK(fwrite(blob, 1, blen, f) == blen);
    rewind(f);
    memset(&g, 0, sizeof(g));
    g.nch = 1;
    memset(&pr, 0, sizeof(pr));
    rc = tr_real_probe_frame(NULL, f, &g, 0, 0, 1, &work, UINT64_MAX, &pr);
    TASK_CHECK(rc == TR_PROBE_VALID && pr.valid);
    TASK_CHECK(pr.next_off == blen);
    TASK_CHECK(work == 8ull * elen + 32ull + 1ull);
    fclose(f);
    free(blob);

    /* Runaway all-ones stream: bounded syntax rejection, no hang/OOB. */
    {
        enum { RUN = 140000 };
        uint8_t *run = (uint8_t *)malloc(RUN + 8);
        uint64_t w2 = 0;
        if (!run) return 1;
        memset(run, 0xff, RUN);
        memset(run + RUN, 0x00, 8);
        f = tmpfile();
        TASK_CHECK(f != NULL);
        TASK_CHECK(fwrite(run, 1, RUN + 8, f) == (size_t)(RUN + 8));
        rewind(f);
        memset(&pr, 0, sizeof(pr));
        rc = tr_real_probe_frame(NULL, f, &g, 0, 0, 1, &w2, UINT64_MAX, &pr);
        TASK_CHECK(rc == TR_PROBE_INVALID);
        TASK_CHECK(pr.reason == TR_REASON_SYNTAX);
        fclose(f);

        /* Tiny budget must abort the same probe with LIMIT. */
        f = tmpfile();
        TASK_CHECK(f != NULL);
        TASK_CHECK(fwrite(run, 1, RUN + 8, f) == (size_t)(RUN + 8));
        rewind(f);
        memset(&pr, 0, sizeof(pr));
        w2 = 0;
        rc = tr_real_probe_frame(NULL, f, &g, 0, 0, 1, &w2, 10, &pr);
        TASK_CHECK(rc == TR_PROBE_LIMIT);
        fclose(f);
        free(run);
    }
    return 0;
}

static int case_boundaries_short_tail_eof(void)
{
    /* 137 symbols mirrors the demo's short last frame. */
    size_t blen = 0, elen = 0;
    uint8_t *blob = tc_build_frame(137, NULL, &blen, &elen);
    FILE *f;
    struct tr_geom g;
    struct tr_probe_result pr;
    uint64_t work = 0;
    int rc;
    TASK_CHECK(blob != NULL);
    memset(&g, 0, sizeof(g));
    g.nch = 1;

    /* Frame sitting at offset 64 and ending exactly at EOF. */
    f = tmpfile();
    TASK_CHECK(f != NULL);
    {
        uint8_t pad[64];
        memset(pad, 0x2b, sizeof(pad));
        TASK_CHECK(fwrite(pad, 1, sizeof(pad), f) == sizeof(pad));
    }
    TASK_CHECK(fwrite(blob, 1, blen, f) == blen);
    fflush(f);
    TASK_CHECK(ftell(f) == (long)(64 + blen));
    rewind(f);
    memset(&pr, 0, sizeof(pr));
    rc = tr_real_probe_frame(NULL, f, &g, 2, 64, 137, &work, UINT64_MAX, &pr);
    TASK_CHECK(rc == TR_PROBE_VALID && pr.valid);
    TASK_CHECK(pr.next_off == 64 + blen);
    fclose(f);

    /* Truncated frame blob: must be rejected, not read past EOF. */
    f = tmpfile();
    TASK_CHECK(f != NULL);
    TASK_CHECK(fwrite(blob, 1, blen > 10 ? blen - 10 : 1, f) ==
               (size_t)(blen > 10 ? blen - 10 : 1));
    rewind(f);
    memset(&pr, 0, sizeof(pr));
    work = 0;
    rc = tr_real_probe_frame(NULL, f, &g, 2, 0, 137, &work, UINT64_MAX, &pr);
    TASK_CHECK(rc == TR_PROBE_INVALID);
    fclose(f);
    free(blob);
    return 0;
}

static int case_boundaries_header_geometry(void)
{
    struct tc_real r;
    struct tr_geom g;
    struct tta_recover_limits lim = {1048576, UINT64_MAX};
    struct tta_recover_report rep;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    TASK_CHECK(tr_read_geometry(r.f, &g) == TTA_RECOVER_OK);
    TASK_CHECK(g.frame_count == 3 && g.std_samples == 8359 &&
               g.last_samples == 137 && g.body_off == 38);
    tc_real_free(&r);

    TASK_CHECK(tc_make_real(48000, 50155u * 3u + 77u, 2, 24, &r) == 0);
    TASK_CHECK(tr_read_geometry(r.f, &g) == TTA_RECOVER_OK);
    TASK_CHECK(g.frame_count == 4 && g.std_samples == 50155 &&
               g.last_samples == 77 && g.nch == 2 && g.depth == 3 &&
               g.body_off == 42);
    tc_real_free(&r);

    TASK_CHECK(tc_make_real(8000, 8359, 1, 24, &r) == 0);
    TASK_CHECK(tr_read_geometry(r.f, &g) == TTA_RECOVER_OK);
    TASK_CHECK(g.frame_count == 1 && g.std_samples == 8359 &&
               g.last_samples == 8359 && g.body_off == 30);

    /* Bad header CRC -> FORMAT through the public API. */
    {
        struct tc_dam d;
        TASK_CHECK(tc_build_tabletrash(&r, &d) == 0);
        d.buf[18] ^= 0x01u; /* corrupt the stored header CRC */
        fclose(d.in);
        d.in = tmpfile();
        TASK_CHECK(d.in != NULL);
        TASK_CHECK(fwrite(d.buf, 1, (size_t)d.size, d.in) == (size_t)d.size);
        rewind(d.in);
        out = tc_new_output();
        TASK_CHECK(out != NULL);
        tc_sentinel_report(&rep);
        rc = tta_recover(d.in, out, &lim, &rep);
        TASK_CHECK(rc == TTA_RECOVER_FORMAT);
        TASK_CHECK(tc_report_is_sentinel(&rep));
        TASK_CHECK(tc_output_is_empty(out));
        fclose(out);
        tc_dam_free(&d);
    }

    /* Bad magic -> FORMAT. */
    {
        struct tc_dam d;
        TASK_CHECK(tc_build_tabletrash(&r, &d) == 0);
        d.buf[0] = 'X';
        fclose(d.in);
        d.in = tmpfile();
        TASK_CHECK(d.in != NULL);
        TASK_CHECK(fwrite(d.buf, 1, (size_t)d.size, d.in) == (size_t)d.size);
        rewind(d.in);
        out = tc_new_output();
        TASK_CHECK(out != NULL);
        rc = tta_recover(d.in, out, &lim, &rep);
        TASK_CHECK(rc == TTA_RECOVER_FORMAT);
        fclose(out);
        tc_dam_free(&d);
    }

    tc_real_free(&r);
    return 0;
}

/* ================================================================== */
/* RECOVERY group                                                       */
/* ================================================================== */

static int case_recovery_clean_mono(void)
{
    struct tc_real r;
    struct tta_recover_limits lim = {1048576, UINT64_MAX};
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(r.f, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.samples_written == 16855);
    TASK_CHECK(rep.lost_frames == 0);
    TASK_CHECK(rep.lost_frame == UINT64_MAX);
    TASK_CHECK(rep.skipped_bytes == 0);
    TASK_CHECK(rep.probes == 3);
    TASK_CHECK(rep.work > 0);
    expected = tc_expected_pcm(&r, UINT32_MAX);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    TASK_CHECK(tc_check_demo_wave(out, 16855, 0) == 0);
    TASK_CHECK(tc_file_matches_buffer(r.f, r.buf, (size_t)r.size) == 0);
    free(expected);
    fclose(out);
    tc_real_free(&r);
    return 0;
}

static int case_recovery_clean_stereo24(void)
{
    struct tc_real r;
    struct tta_recover_limits lim = {1048576, UINT64_MAX};
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 2, 24, &r) == 0);
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(r.f, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.samples_written == 16855);
    TASK_CHECK(rep.lost_frames == 0);
    expected = tc_expected_pcm(&r, UINT32_MAX);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    free(expected);
    fclose(out);
    tc_real_free(&r);
    return 0;
}

static int case_recovery_clean_garbage_table(void)
{
    struct tc_real r;
    struct tc_dam d;
    struct tta_recover_limits lim = {1048576, UINT64_MAX};
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    TASK_CHECK(tc_build_tabletrash(&r, &d) == 0);
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.lost_frames == 0 && rep.lost_frame == UINT64_MAX);
    TASK_CHECK(rep.probes == 3);
    expected = tc_expected_pcm(&r, UINT32_MAX);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    TASK_CHECK(tc_file_matches_buffer(d.in, d.buf, (size_t)d.size) == 0);
    free(expected);
    fclose(out);
    tc_dam_free(&d);
    tc_real_free(&r);
    return 0;
}

static int case_recovery_demo_crc_corrupt(void)
{
    struct tc_real r;
    struct tc_dam d;
    struct tta_recover_limits lim = {1048576, UINT64_MAX};
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    TASK_CHECK(tc_build_crcdamage(&r, 1, 0x00, &d) == 0);
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    tc_sentinel_report(&rep);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.lost_frames == 1);
    TASK_CHECK(rep.lost_frame == 1);
    TASK_CHECK(rep.skipped_bytes == r.len[1]); /* in-place damage span */
    TASK_CHECK(rep.probes == 10113);           /* 2 prefix/fail + 10111 positions */
    TASK_CHECK(rep.work > 0);
    expected = tc_expected_pcm(&r, 1);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    TASK_CHECK(tc_check_demo_wave(out, 16855, 1) == 0);
    TASK_CHECK(tc_file_matches_buffer(d.in, d.buf, (size_t)d.size) == 0);
    free(expected);
    fclose(out);
    tc_dam_free(&d);
    tc_real_free(&r);
    return 0;
}

static int case_recovery_replace_lengths(void)
{
    static const uint64_t Ds[] = {1, 7, 64, 1000};
    struct tc_real r;
    uint32_t di;
    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    for (di = 0; di < sizeof(Ds) / sizeof(Ds[0]); ++di) {
        uint64_t D = Ds[di];
        struct tc_dam d;
        struct tta_recover_limits lim;
        struct tta_recover_report rep;
        uint8_t *expected;
        FILE *out;
        int rc;
        TASK_CHECK(tc_build_replace(&r, 1, D, (uint8_t)(0x40 + di), &d) == 0);
        out = tc_new_output();
        TASK_CHECK(out != NULL);
        lim.scan_bytes = D; /* window ends exactly at the true candidate */
        lim.max_work = UINT64_MAX;
        rc = tta_recover(d.in, out, &lim, &rep);
        TASK_CHECK(rc == TTA_RECOVER_OK);
        TASK_CHECK(rep.lost_frames == 1);
        TASK_CHECK(rep.lost_frame == 1);
        TASK_CHECK(rep.skipped_bytes == D);
        TASK_CHECK(rep.probes == 2 + D); /* linear 2 + D window positions */
        expected = tc_expected_pcm(&r, 1);
        TASK_CHECK(expected != NULL);
        TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
        TASK_CHECK(tc_check_demo_wave(out, 16855, 1) == 0);
        TASK_CHECK(tc_file_matches_buffer(d.in, d.buf, (size_t)d.size) == 0);
        free(expected);
        fclose(out);
        tc_dam_free(&d);
    }
    tc_real_free(&r);
    return 0;
}

static int case_recovery_five_frames(void)
{
    unsigned samples = 8359u * 4u + 137u; /* F=5: four full + short tail */
    struct tc_real r;
    struct tc_dam d;
    struct tta_recover_limits lim = {37, UINT64_MAX};
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;
    TASK_CHECK(tc_make_real(8000, samples, 1, 16, &r) == 0);
    TASK_CHECK(r.F == 5);
    TASK_CHECK(tc_build_replace(&r, 2, 37, 0x77, &d) == 0);
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.lost_frame == 2);
    TASK_CHECK(rep.skipped_bytes == 37);
    expected = tc_expected_pcm(&r, 2);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    free(expected);
    fclose(out);
    tc_dam_free(&d);
    tc_real_free(&r);
    return 0;
}

static int case_recovery_stereo_damaged(void)
{
    /* 2 channels / 16 bit: middle full frame replaced by 123 bad bytes,
     * table trashed; the lost interval is zeroed in interleaved PCM. */
    struct tc_real r;
    struct tc_dam d;
    struct tta_recover_limits lim = {123, UINT64_MAX};
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 2, 16, &r) == 0);
    TASK_CHECK(r.rawbytes == 16855u * 2u * 2u);
    TASK_CHECK(tc_build_replace(&r, 1, 123, 0x5b, &d) == 0);
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.samples_written == 16855); /* frames, not channel values */
    TASK_CHECK(rep.lost_frame == 1);
    TASK_CHECK(rep.skipped_bytes == 123);
    expected = tc_expected_pcm(&r, 1);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    /* Explicit interleaved sample check around the lost interval. */
    {
        fflush(out);
        rewind(out);
        for (unsigned i = 0; i < 16855; ++i) {
            for (unsigned c = 0; c < 2; ++c) {
                int lo = fgetc(out), hi = fgetc(out);
                int16_t got = (int16_t)((unsigned)lo | ((unsigned)hi << 8));
                int expected_v = (i >= 8359u && i < 16718u)
                              ? 0 : (int)((i * (71u + c * 36u)) % 6000u) - 3000;
                if (got != expected_v) {
                    fprintf(stderr, "[tc] stereo sample i=%u c=%u got %d exp %d\n",
                            i, c, (int)got, expected_v);
                    return 1;
                }
            }
        }
        TASK_CHECK(fgetc(out) == EOF);
    }
    free(expected);
    fclose(out);
    tc_dam_free(&d);
    tc_real_free(&r);
    return 0;
}

/*
 * Counterexample: the first candidate in the scan solves one complete frame
 * (a independently bit-built 8359-sample frame with valid CRC) but cannot
 * close the remaining suffix; the real suffix starts later and is unique.
 */
static int case_recovery_decoy_deadend(void)
{
    unsigned samples = 8359u * 3u + 137u; /* F=4 */
    enum { JUNK_LEN = 64 };
    struct tc_real r;
    size_t decoy_len = 0, decoy_ent = 0;
    uint8_t *decoy;
    uint8_t *blob;
    long total;
    uint64_t b, c0, junk_off, cstar, scan;
    FILE *in;
    struct tr_geom g;
    struct tr_probe_result pr;
    uint64_t work = 0;
    struct tta_recover_limits lim;
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;
    size_t pos;

    TASK_CHECK(tc_make_real(8000, samples, 1, 16, &r) == 0);
    TASK_CHECK(r.F == 4);
    decoy = tc_build_frame(8359, NULL, &decoy_len, &decoy_ent);
    TASK_CHECK(decoy != NULL);

    b = r.start[1];                       /* first failed frame = source 1 */
    c0 = b + 1;                           /* scan starts at b+1: the decoy */
    junk_off = c0 + decoy_len;
    cstar = junk_off + JUNK_LEN;          /* real frame 2 start */
    total = (long)b + 1 + (long)decoy_len + JUNK_LEN +
            (r.size - (long)r.start[2]);
    blob = (uint8_t *)malloc((size_t)total);
    TASK_CHECK(blob != NULL);
    memcpy(blob, r.buf, (size_t)b);       /* header + trashed-able table + frame0 */
    tc_trash_table(blob, &r, 0x12);
    blob[b] = 0xff;                       /* bad byte at b makes frame 1 fail */
    memcpy(blob + c0, decoy, decoy_len);  /* decoy: valid single frame */
    for (pos = 0; pos < JUNK_LEN; ++pos)
        blob[junk_off + pos] = (uint8_t)(0x10 + (pos * 13u) % 200u);
    memcpy(blob + cstar, r.buf + r.start[2],
           (size_t)(r.size - (long)r.start[2])); /* real frames 2..3 */

    in = tmpfile();
    TASK_CHECK(in != NULL);
    TASK_CHECK(fwrite(blob, 1, (size_t)total, in) == (size_t)total);
    fflush(in);
    rewind(in);

    TASK_CHECK(tr_read_geometry(in, &g) == TTA_RECOVER_OK);
    memset(&pr, 0, sizeof(pr));
    rc = tr_real_probe_frame(NULL, in, &g, 1, b, 8359, &work, UINT64_MAX, &pr);
    TASK_CHECK(rc != TR_PROBE_VALID || !pr.valid); /* b is the bad frame */

    memset(&pr, 0, sizeof(pr)); work = 0;
    rc = tr_real_probe_frame(NULL, in, &g, 2, c0, 8359, &work, UINT64_MAX, &pr);
    TASK_CHECK(rc == TR_PROBE_VALID && pr.valid); /* decoy solves frame 2 */
    TASK_CHECK(pr.next_off == c0 + decoy_len);

    memset(&pr, 0, sizeof(pr)); work = 0;
    rc = tr_real_probe_frame(NULL, in, &g, 3, junk_off, 137, &work,
                             UINT64_MAX, &pr);
    TASK_CHECK(rc != TR_PROBE_VALID || !pr.valid); /* ...but not the tail */

    scan = cstar - b;
    TASK_CHECK(scan <= 1048576u);
    lim.scan_bytes = scan;
    lim.max_work = UINT64_MAX;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.lost_frame == 1);
    TASK_CHECK(rep.skipped_bytes == scan); /* decoy never won */
    expected = tc_expected_pcm(&r, 1);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    TASK_CHECK(tc_check_demo_wave(out, (unsigned)samples, 1) == 0);

    fclose(out);
    fclose(in);
    free(expected);
    free(blob);
    free(decoy);
    tc_real_free(&r);
    return 0;
}

static int case_recovery_no_path_and_retry(void)
{
    struct tc_real r;
    struct tc_dam d;
    struct tta_recover_limits lim;
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    TASK_CHECK(tc_build_replace(&r, 1, 512, 0x99, &d) == 0);

    /* True suffix is at b+512; a 16 byte window cannot reach it. */
    lim.scan_bytes = 16;
    lim.max_work = UINT64_MAX;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    tc_sentinel_report(&rep);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_NO_PATH);
    TASK_CHECK(tc_report_is_sentinel(&rep));
    TASK_CHECK(tc_output_is_empty(out));
    fclose(out);

    /* Relax the scan window and retry the same input: success. */
    lim.scan_bytes = 1048576;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.lost_frame == 1 && rep.skipped_bytes == 512);
    expected = tc_expected_pcm(&r, 1);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    free(expected);
    fclose(out);
    tc_dam_free(&d);
    tc_real_free(&r);
    return 0;
}

static int case_recovery_first_last_damage(void)
{
    struct tc_real r;
    struct tc_dam d;
    struct tta_recover_limits lim = {1048576, UINT64_MAX};
    struct tta_recover_report rep;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);

    /* First frame damaged: no good predecessor -> NO_PATH. */
    TASK_CHECK(tc_build_crcdamage(&r, 0, 0x01, &d) == 0);
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    tc_sentinel_report(&rep);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_NO_PATH);
    TASK_CHECK(tc_report_is_sentinel(&rep));
    TASK_CHECK(tc_output_is_empty(out));
    fclose(out);
    tc_dam_free(&d);

    /* Last frame damaged: no good successor -> NO_PATH. */
    TASK_CHECK(tc_build_crcdamage(&r, 2, 0x02, &d) == 0);
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_NO_PATH);
    TASK_CHECK(tc_report_is_sentinel(&rep));
    TASK_CHECK(tc_output_is_empty(out));
    fclose(out);
    tc_dam_free(&d);

    tc_real_free(&r);
    return 0;
}

/* ---- test-only frame probe double for planning branches ------------ */

struct tc_double_script {
    uint64_t b;
    uint64_t root1, root2;
    uint64_t file_size;
    uint64_t work_each;
    int mode; /* 0 = two complete candidates, 1 = none, 2 = budget storm */
};

static int tc_fake_probe(void *ctx, FILE *input, const struct tr_geom *g,
                         uint32_t src_index, uint64_t start,
                         uint32_t exp_samples, uint64_t *work,
                         uint64_t work_cap, struct tr_probe_result *res)
{
    struct tc_double_script *s = (struct tc_double_script *)ctx;
    (void)input; (void)g; (void)exp_samples; (void)work_cap;
    memset(res, 0, sizeof(*res));
    *work += s->work_each;

    if (src_index == 0) {
        /* good prefix frame 0: 38 -> 1038 == s->b */
        res->valid = 1;
        res->frame_bytes = 1000;
        res->next_off = start + 1000;
        return TR_PROBE_VALID;
    }
    if (src_index == 1) {
        /* first failed frame at b */
        return TR_PROBE_INVALID;
    }
    if (s->mode == 1)
        return TR_PROBE_INVALID;

    /* Suffix frames start at source index 2. */
    if (src_index == 2) {
        if (s->mode == 2) {
            res->valid = 1;
            res->frame_bytes = 1;
            res->next_off = start + 1;
            return TR_PROBE_VALID;
        }
        if (start == s->root1) {
            res->valid = 1;
            res->frame_bytes = 100;
            res->next_off = start + 100;
            return TR_PROBE_VALID;
        }
        if (start == s->root2) {
            res->valid = 1;
            res->frame_bytes = 200;
            res->next_off = start + 200;
            return TR_PROBE_VALID;
        }
        return TR_PROBE_INVALID;
    }
    /* src_index == 3 (last frame of the F=4 scripted geometry): close EOF. */
    res->valid = 1;
    res->frame_bytes = 4;
    res->next_off = s->file_size;
    return TR_PROBE_VALID;
}

static int case_recovery_probe_double_branches(void)
{
    struct tr_geom g;
    struct tta_recover_limits lim;
    struct tr_plan plan;
    struct tta_recover_report rep;
    struct tc_double_script s;
    FILE *in;
    int rc;

    memset(&g, 0, sizeof(g));
    g.nch = 1; g.bps = 16; g.rate = 8000; g.samples = 25274;
    g.depth = 2; g.std_samples = 8359; g.last_samples = 137;
    g.frame_count = 4; g.body_off = 38; g.file_size = 10000;
    in = tmpfile();
    TASK_CHECK(in != NULL);

    /* Two scripted complete candidates -> AMBIGUOUS, exact probe counts. */
    memset(&s, 0, sizeof(s));
    s.b = 1038;
    s.root1 = s.b + 50;  /* 1088 */
    s.root2 = s.b + 120; /* 1158 */
    s.file_size = 10000;
    s.work_each = 1;
    s.mode = 0;
    lim.scan_bytes = 2000; /* window c = 1039..3038, 2000 positions */
    lim.max_work = UINT64_MAX;
    memset(&plan, 0, sizeof(plan));
    rc = tr_plan_run(in, &g, &lim, tc_fake_probe, &s, &plan, &rep);
    TASK_CHECK(rc == TTA_RECOVER_AMBIGUOUS);
    TASK_CHECK(rep.probes == 2004); /* 2 linear + 2000 first-frames + 2 tails */
    TASK_CHECK(rep.work == 2004);
    tr_plan_free(&plan);

    /* No complete candidate -> NO_PATH, 2002 probes. */
    s.mode = 1;
    memset(&plan, 0, sizeof(plan));
    rc = tr_plan_run(in, &g, &lim, tc_fake_probe, &s, &plan, &rep);
    TASK_CHECK(rc == TTA_RECOVER_NO_PATH);
    TASK_CHECK(rep.probes == 2002);
    TASK_CHECK(rep.work == 2002);
    tr_plan_free(&plan);

    /* Budget storm with the double: planner aborts at probe #6. */
    s.mode = 2;
    s.work_each = 100;
    lim.max_work = 500;
    memset(&plan, 0, sizeof(plan));
    rc = tr_plan_run(in, &g, &lim, tc_fake_probe, &s, &plan, &rep);
    TASK_CHECK(rc == TTA_RECOVER_LIMIT);
    TASK_CHECK(rep.probes == 6);
    TASK_CHECK(rep.work == 600);
    tr_plan_free(&plan);

    fclose(in);
    return 0;
}

static int case_recovery_io_output(void)
{
    struct tc_real r;
    struct tta_recover_limits lim = {1048576, UINT64_MAX};
    struct tta_recover_report rep;
    char tiny[8];
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    out = fmemopen(tiny, sizeof(tiny), "w+b");
    TASK_CHECK(out != NULL);
    rc = tta_recover(r.f, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_IO);
    fclose(out);
    tc_real_free(&r);
    return 0;
}

/* ================================================================== */
/* LIMITS group                                                         */
/* ================================================================== */

static int case_limits_invalid_arguments(void)
{
    FILE *in = tmpfile();
    FILE *out = tmpfile();
    struct tta_recover_limits lim = {1048576, 1};
    struct tta_recover_report rep;
    TASK_CHECK(in != NULL && out != NULL);

    TASK_CHECK(tta_recover(NULL, out, &lim, &rep) == TTA_RECOVER_INVALID);
    TASK_CHECK(tta_recover(in, NULL, &lim, &rep) == TTA_RECOVER_INVALID);
    TASK_CHECK(tta_recover(in, out, NULL, &rep) == TTA_RECOVER_INVALID);
    TASK_CHECK(tta_recover(in, out, &lim, NULL) == TTA_RECOVER_INVALID);
    TASK_CHECK(tta_recover(in, in, &lim, &rep) == TTA_RECOVER_INVALID);

    lim.scan_bytes = 0;
    TASK_CHECK(tta_recover(in, out, &lim, &rep) == TTA_RECOVER_INVALID);
    lim.scan_bytes = 1048577;
    TASK_CHECK(tta_recover(in, out, &lim, &rep) == TTA_RECOVER_INVALID);
    lim.scan_bytes = 1048576;
    lim.max_work = 0;
    TASK_CHECK(tta_recover(in, out, &lim, &rep) == TTA_RECOVER_INVALID);

    /* scan_bytes == 1 is the lower bound: validation passes; the empty
     * tmpfile then fails as FORMAT (short header), not INVALID. */
    lim.scan_bytes = 1;
    lim.max_work = 1;
    TASK_CHECK(tta_recover(in, out, &lim, &rep) == TTA_RECOVER_FORMAT);

    fclose(in);
    fclose(out);
    return 0;
}

static int case_limits_exact_budget_and_retry(void)
{
    struct tc_real r;
    struct tc_dam d;
    struct tta_recover_limits lim;
    struct tta_recover_report rep;
    struct tta_recover_report rep2;
    struct tta_recover_report sentinel;
    uint8_t *expected;
    FILE *out;
    uint64_t W, P;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    TASK_CHECK(tc_build_replace(&r, 1, 17, 0x66, &d) == 0);

    /* Generous run establishes the deterministic total work/probe count. */
    lim.scan_bytes = 17;
    lim.max_work = UINT64_MAX;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    W = rep.work;
    P = rep.probes;
    TASK_CHECK(W > 0 && P == 19);
    expected = tc_expected_pcm(&r, 1);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    free(expected);
    fclose(out);

    /* Budget exactly equal to the measured work: still success, identical
     * counters (the limit is inclusive: work > max_work aborts). */
    lim.max_work = W;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    memset(&rep2, 0, sizeof(rep2));
    rc = tta_recover(d.in, out, &lim, &rep2);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep2.work == W);
    TASK_CHECK(rep2.probes == P);
    fclose(out);

    /* One unit less: LIMIT, report/output untouched. */
    lim.max_work = W - 1;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    tc_sentinel_report(&sentinel);
    rc = tta_recover(d.in, out, &lim, &sentinel);
    TASK_CHECK(rc == TTA_RECOVER_LIMIT);
    TASK_CHECK(tc_report_is_sentinel(&sentinel));
    TASK_CHECK(tc_output_is_empty(out));
    fclose(out);

    /* Relax the budget again and retry: success with correct audio. */
    lim.max_work = W;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep2);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    expected = tc_expected_pcm(&r, 1);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    free(expected);
    fclose(out);

    tc_dam_free(&d);
    tc_real_free(&r);
    return 0;
}

/* Budget that is enough to validate the winning candidate but not to finish
 * the remaining scan tail -> LIMIT after a candidate was already found. */
static int case_limits_candidate_then_overrun(void)
{
    struct tc_real r;
    struct tc_dam d;
    struct tr_geom g;
    struct tr_probe_result pr;
    struct tr_plan plan;
    struct tta_recover_limits lim;
    struct tta_recover_report rep;
    struct tta_recover_report sentinel;
    uint8_t *expected;
    FILE *out;
    uint64_t work = 0, probes = 0;
    uint64_t b, cstar, hi, c, w_winner = 0, p_winner = 0, w_total = 0;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    TASK_CHECK(tc_build_replace(&r, 1, 17, 0x67, &d) == 0);
    b = d.b;
    cstar = d.cstar; /* b + 17, true frame 2 start */

    TASK_CHECK(tr_read_geometry(d.in, &g) == TTA_RECOVER_OK);

    /* Replay the planning probe sequence with the real probe to measure the
     * work consumed right after the unique winner is validated. */
    memset(&pr, 0, sizeof(pr));
    rc = tr_real_probe_frame(NULL, d.in, &g, 0, g.body_off, g.std_samples,
                              &work, UINT64_MAX, &pr);
    ++probes;
    TASK_CHECK(rc == TR_PROBE_VALID && pr.valid);
    memset(&pr, 0, sizeof(pr));
    rc = tr_real_probe_frame(NULL, d.in, &g, 1, b, g.std_samples,
                              &work, UINT64_MAX, &pr);
    ++probes;
    TASK_CHECK(rc == TR_PROBE_INVALID);

    hi = b + 21; /* scan window: 17 bad bytes + winner + 4 tail positions */
    for (c = b + 1; c <= hi; ++c) {
        memset(&pr, 0, sizeof(pr));
        rc = tr_real_probe_frame(NULL, d.in, &g, 2, c, g.last_samples,
                                  &work, UINT64_MAX, &pr);
        ++probes;
        if (c == cstar) {
            TASK_CHECK(rc == TR_PROBE_VALID && pr.valid);
            TASK_CHECK(pr.next_off == (uint64_t)d.size);
            w_winner = work;
            p_winner = probes;
        }
    }
    w_total = work;
    TASK_CHECK(w_winner > 0 && w_winner < w_total);
    TASK_CHECK(p_winner < probes);

    /* Internal planner with the winner-level budget aborts in the tail. */
    lim.scan_bytes = 21;
    lim.max_work = w_winner;
    memset(&plan, 0, sizeof(plan));
    rc = tr_plan_run(d.in, &g, &lim, tr_real_probe_frame, NULL, &plan, &rep);
    TASK_CHECK(rc == TTA_RECOVER_LIMIT);
    TASK_CHECK(rep.probes > p_winner);
    tr_plan_free(&plan);

    /* Public API behaves atomically with the same tight budget. */
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    tc_sentinel_report(&sentinel);
    rc = tta_recover(d.in, out, &lim, &sentinel);
    TASK_CHECK(rc == TTA_RECOVER_LIMIT);
    TASK_CHECK(tc_report_is_sentinel(&sentinel));
    TASK_CHECK(tc_output_is_empty(out));
    fclose(out);

    /* Enough budget for the whole window -> success and exact audio. */
    lim.max_work = w_total;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.skipped_bytes == 17);
    expected = tc_expected_pcm(&r, 1);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    free(expected);
    fclose(out);

    tc_dam_free(&d);
    tc_real_free(&r);
    return 0;
}

static int case_limits_scan_boundary(void)
{
    struct tc_real r;
    struct tc_dam d;
    struct tta_recover_limits lim;
    struct tta_recover_report rep;
    uint8_t *expected;
    FILE *out;
    int rc;

    TASK_CHECK(tc_make_real(8000, 16855, 1, 16, &r) == 0);
    TASK_CHECK(tc_build_replace(&r, 1, 8, 0x88, &d) == 0);

    /* scan = D-1: the true start b+8 is just outside the window. */
    lim.scan_bytes = 7;
    lim.max_work = UINT64_MAX;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_NO_PATH);
    fclose(out);

    /* scan = D: the candidate at b+8 is the inclusive last position. */
    lim.scan_bytes = 8;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.skipped_bytes == 8);
    expected = tc_expected_pcm(&r, 1);
    TASK_CHECK(expected != NULL);
    TASK_CHECK(tc_check_output_bytes(out, expected, r.rawbytes) == 0);
    free(expected);
    fclose(out);

    /* Maximum allowed window (clamped to EOF) still resolves uniquely. */
    lim.scan_bytes = 1048576;
    out = tc_new_output();
    TASK_CHECK(out != NULL);
    rc = tta_recover(d.in, out, &lim, &rep);
    TASK_CHECK(rc == TTA_RECOVER_OK);
    TASK_CHECK(rep.skipped_bytes == 8);
    fclose(out);

    tc_dam_free(&d);
    tc_real_free(&r);
    return 0;
}

/* ================================================================== */
/* case registry                                                        */
/* ================================================================== */

const struct task_case task_cases[] = {
    {"boundaries", "synthetic_basic_frame",      case_boundaries_synthetic_basic},
    {"boundaries", "zero_padding_and_crc",       case_boundaries_padding_and_crc},
    {"boundaries", "long_unary_and_runaway",     case_boundaries_long_unary},
    {"boundaries", "short_tail_tight_eof",       case_boundaries_short_tail_eof},
    {"boundaries", "header_geometry_and_crc",     case_boundaries_header_geometry},

    {"recovery",   "clean_mono_exact",            case_recovery_clean_mono},
    {"recovery",   "clean_stereo24_exact",        case_recovery_clean_stereo24},
    {"recovery",   "clean_garbage_table",         case_recovery_clean_garbage_table},
    {"recovery",   "demo_crc_corrupt_table",     case_recovery_demo_crc_corrupt},
    {"recovery",   "replace_middle_lengths",      case_recovery_replace_lengths},
    {"recovery",   "five_frame_suffix_chain",     case_recovery_five_frames},
    {"recovery",   "stereo_damaged_middle",        case_recovery_stereo_damaged},
    {"recovery",   "decoy_one_frame_deadend",    case_recovery_decoy_deadend},
    {"recovery",   "no_path_window_and_retry",   case_recovery_no_path_and_retry},
    {"recovery",   "first_and_last_damage",      case_recovery_first_last_damage},
    {"recovery",   "probe_double_plan_branches",  case_recovery_probe_double_branches},
    {"recovery",   "output_io_error",            case_recovery_io_output},

    {"limits",     "invalid_arguments",          case_limits_invalid_arguments},
    {"limits",     "exact_budget_and_retry",      case_limits_exact_budget_and_retry},
    {"limits",     "candidate_found_then_overrun",case_limits_candidate_then_overrun},
    {"limits",     "scan_window_boundary",        case_limits_scan_boundary},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
