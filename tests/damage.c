/*
 * tests/damage.c - assertions for the damage-aware PDMP3 session.
 *
 * Registers three task_cases groups (validity, synthesis, streaming) consumed
 * by task_support/driver.c. Every assertion goes through TASK_CHECK; this
 * file deliberately defines no main().
 *
 * The damage oracle below re-derives span dependence from the contract's
 * tape coordinates and the fixture maps independently of pdmp3_damage.c.
 */
#include "check.h"
#include "pdmp3_damage.h"
#include "pdmp3_internal.h"
#include "frame_fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TC_MAX_FRAMES 48u
#define TC_FRAMES (TC_MAX_FRAMES * 1152u)
#define TC_STREAM_CAP (TC_MAX_FRAMES * 1600u + 4096u)

static unsigned char tc_stream[TC_STREAM_CAP];
static unsigned char tc_known[TC_STREAM_CAP];
static int16_t tc_pcm[TC_FRAMES * 2u];
static uint8_t tc_mask[TC_FRAMES];
static int16_t tc_ref[TC_FRAMES * 2u];

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static long tc_abs16(int16_t v) { return v < 0 ? -(long)v : (long)v; }

static long tc_granule_energy(const int16_t *pcm, unsigned ch,
                              size_t granule_frame0, unsigned which_ch) {
    long e = 0;
    for (unsigned j = 0; j < 576; j++) {
        int16_t v;
        if (ch == 1) v = pcm[granule_frame0 + j];
        else v = pcm[2u * (granule_frame0 + j) + which_ch];
        e += tc_abs16(v);
    }
    return e;
}

static size_t tc_count_diffs(const int16_t *a, const int16_t *b, size_t samples,
                            long *maxdiff) {
    size_t d = 0;
    long mx = 0;
    for (size_t i = 0; i < samples; i++) {
        long dd = (long)a[i] - (long)b[i];
        if (dd < 0) dd = -dd;
        if (dd > mx) mx = dd;
        if (dd != 0) d++;
    }
    if (maxdiff) *maxdiff = mx;
    return d;
}

/* Run the damage session with explicit feed/read fragmentation. */
typedef struct {
    size_t feed_chunk;   /* bytes per feed call; 0 = whole buffer */
    size_t read_cap;     /* channel frames per read call */
    int finish;          /* call pdmp3_damage_finish after feeding */
} tc_opt;

static int tc_drive(const unsigned char *data, const unsigned char *known,
                    size_t len, unsigned ch, const tc_opt *opt,
                    int16_t *pcm, uint8_t *mask, size_t cap_frames,
                    size_t *out_frames, int *terminal) {
    pdmp3_damage_session *s = pdmp3_damage_new();
    size_t fo = 0, nf = 0;
    int finished = 0, term = PDMP3_DAMAGE_OK;
    size_t fc = opt->feed_chunk ? opt->feed_chunk : len;
    size_t rc_cap = opt->read_cap ? opt->read_cap : 576u;
    if (!s) return -1;

    for (;;) {
        if (fo < len) {
            size_t c = len - fo;
            int rc;
            if (c > fc) c = fc;
            rc = pdmp3_damage_feed(s, data + fo, known ? known + fo : NULL, c);
            if (rc == PDMP3_DAMAGE_OK) { fo += c; continue; }
            if (rc != PDMP3_DAMAGE_NO_SPACE) { term = rc; goto out; }
            /* ring full: fall through to drain output, then retry */
        } else if (opt->finish && !finished) {
            int rc = pdmp3_damage_finish(s);
            if (rc != PDMP3_DAMAGE_OK) { term = rc; goto out; }
            finished = 1;
        }
        if (nf >= cap_frames) { term = PDMP3_DAMAGE_NO_SPACE; goto out; }
        {
            size_t want = rc_cap;
            size_t done = 0;
            int rc;
            if (want > cap_frames - nf) want = cap_frames - nf;
            rc = pdmp3_damage_read(s, pcm + (size_t)ch * nf, mask + nf,
                                   want, &done);
            if (rc == PDMP3_DAMAGE_OK) { nf += done; continue; }
            if (rc == PDMP3_DAMAGE_NEED_MORE || rc == PDMP3_DAMAGE_END ||
                rc == PDMP3_DAMAGE_ERR) { term = rc; goto out; }
            term = rc;
            goto out;
        }
    }
out:
    pdmp3_damage_delete(s);
    *out_frames = nf;
    *terminal = term;
    return 0;
}

/* Exact production-chain reference: Read_Frame + Decode_L3 per frame. */
static size_t tc_reference(const unsigned char *data, size_t len,
                          unsigned nframes, unsigned ch, int16_t *out) {
    pdmp3_handle *d = pdmp3_new(NULL, NULL);
    size_t ns = 0;
    if (!d) return 0;
    memset(d, 0, sizeof(*d));
    if (pdmp3_open_feed(d) != PDMP3_OK) { pdmp3_delete(d); return 0; }
    if (pdmp3_feed(d, data, len) != PDMP3_OK) { pdmp3_delete(d); return 0; }
    for (unsigned f = 0; f < nframes; f++) {
        if (Read_Frame(d) != PDMP3_OK) { pdmp3_delete(d); return 0; }
        Decode_L3(d);
        for (unsigned gr = 0; gr < 2; gr++)
            for (unsigned i = 0; i < 576; i++) {
                uint32_t w = d->out[gr][i];
                if (ch == 1) {
                    out[ns++] = (int16_t)(uint16_t)(w & 0xffffu);
                } else {
                    out[ns++] = (int16_t)(uint16_t)((w >> 16) & 0xffffu);
                    out[ns++] = (int16_t)(uint16_t)(w & 0xffffu);
                }
            }
    }
    pdmp3_delete(d);
    return ns;
}

/* ------------------------------------------------------------------ */
/* Independent damage oracle (contract coordinate rules)               */
/* ------------------------------------------------------------------ */

static void tc_mark_tape_bytes(unsigned char *known, const fx_map *maps,
                               unsigned n, unsigned long long bit_lo,
                               unsigned long long bit_hi_excl) {
    unsigned long long b, b_lo = bit_lo >> 3, b_hi = (bit_hi_excl - 1) >> 3;
    for (b = b_lo; b <= b_hi; b++) {
        size_t off = fx_tape_to_file(maps, n, b);
        if (off != (size_t)-1 && off < TC_STREAM_CAP) known[off] = 0;
    }
}

/* Compute the expected per-granule suppression mask (2*n bytes) from the
 * compressed-byte known array, using only the contract formula. */
static void tc_oracle_masks(const fx_spec *specs, const fx_map *maps, unsigned n,
                            const unsigned char *known, uint8_t *exp_granule) {
    for (unsigned i = 0; i < n; i++) {
        unsigned nch = (specs[i].channels == 1) ? 1u : 2u;
        uint8_t gm[2] = {0, 0};
        for (unsigned gr = 0; gr < 2; gr++) {
            int supp[2] = {0, 0};
            for (unsigned ch = 0; ch < nch; ch++) {
                unsigned k = gr * nch + ch;
                unsigned long long blo = maps[i].span_bit[k] >> 3;
                unsigned long long bhi =
                    (maps[i].span_bit[k] + maps[i].span_len[k] - 1) >> 3;
                int untrusted = 0;
                for (unsigned long long b = blo; b <= bhi; b++) {
                    size_t off = fx_tape_to_file(maps, n, b);
                    if (off == (size_t)-1 || !known[off]) { untrusted = 1; break; }
                }
                /* SCFSI propagation for long-block groups of gr1. */
                if (!untrusted && gr == 1 &&
                    !(specs[i].win[gr][ch] == 2)) {
                    unsigned k0 = ch; /* gr0 same channel */
                    for (unsigned g = 0; g < 4; g++) {
                        if (!specs[i].scfsi[ch][g]) continue;
                        unsigned long long sb = maps[i].sf_bit[k0][g];
                        unsigned long long sl = maps[i].sf_len[k0][g];
                        if (sl == 0) continue;
                        unsigned long long gb0 = sb >> 3;
                        unsigned long long gb1 = (sb + sl - 1) >> 3;
                        for (unsigned long long b = gb0; b <= gb1; b++) {
                            size_t off = fx_tape_to_file(maps, n, b);
                            if (off == (size_t)-1 || !known[off]) {
                                untrusted = 1; break;
                            }
                        }
                        if (untrusted) break;
                    }
                }
                supp[ch] = untrusted;
            }
            if (nch == 1) {
                if (supp[0]) gm[gr] |= PDMP3_DAMAGE_MASK_L;
            } else {
                int joint = (specs[i].mode == 1 && specs[i].mode_ext != 0);
                if (joint && (supp[0] || supp[1])) supp[0] = supp[1] = 1;
                if (supp[0]) gm[gr] |= PDMP3_DAMAGE_MASK_L;
                if (supp[1]) gm[gr] |= PDMP3_DAMAGE_MASK_R;
            }
        }
        exp_granule[2 * i + 0] = gm[0];
        exp_granule[2 * i + 1] = gm[1];
    }
}

static int tc_masks_match(const uint8_t *got, const uint8_t *exp_granule,
                          unsigned n) {
    for (unsigned g = 0; g < 2 * n; g++) {
        for (unsigned j = 0; j < 576; j++) {
            if (got[g * 576 + j] != exp_granule[g]) return 1;
        }
    }
    return 0;
}

/* Build a spec sequence and run the damage session fully trusted,
 * comparing every sample to the production chain. Returns diff count. */
static size_t tc_trusted_battery_one(const char *name, const fx_spec *specs,
                                     unsigned n, unsigned ch) {
    fx_map maps[FX_MAX_FRAMES];
    size_t len = fx_build_sequence(tc_stream, sizeof(tc_stream), specs, n, maps);
    size_t frames = 0, rs = 0, diffs = 0;
    long maxdiff = 0;
    int term = 0;
    tc_opt opt = {4096, 576, 1};
    if (!len) { printf("  [%s] build failed\n", name); return (size_t)-1; }
    if (tc_drive(tc_stream, NULL, len, ch, &opt, tc_pcm, tc_mask,
                 TC_FRAMES, &frames, &term) != 0 || term != PDMP3_DAMAGE_END) {
        printf("  [%s] drive term=%d frames=%zu\n", name, term, frames);
        return (size_t)-1;
    }
    rs = tc_reference(tc_stream, len, n, ch, tc_ref);
    if (frames != (size_t)n * 1152u || rs != frames * ch) {
        printf("  [%s] count frames=%zu refsamples=%zu expected=%zu\n",
               name, frames, rs, (size_t)n * 1152u * ch);
        return (size_t)-1;
    }
    diffs = tc_count_diffs(tc_ref, tc_pcm, rs, &maxdiff);
    for (size_t i = 0; i < frames; i++)
        if (tc_mask[i] != 0) { printf("  [%s] stray mask %u\n", name, tc_mask[i]); return (size_t)-1; }
    printf("  [%s] frames=%zu diffs=%zu maxdiff=%ld\n", name, frames, diffs, maxdiff);
    return diffs;
}

/* ------------------------------------------------------------------ */
/* validity group                                                      */
/* ------------------------------------------------------------------ */

static int case_validity_api(void) {
    pdmp3_damage_session *s = pdmp3_damage_new();
    long rate = -1;
    unsigned ch = 99;
    size_t done = 123;
    int rc;
    TASK_CHECK(s != NULL);

    /* status values from the contract */
    TASK_CHECK(PDMP3_DAMAGE_OK == 0);
    TASK_CHECK(PDMP3_DAMAGE_END == 1);
    TASK_CHECK(PDMP3_DAMAGE_ERR == -1);
    TASK_CHECK(PDMP3_DAMAGE_NEED_MORE == -10);
    TASK_CHECK(PDMP3_DAMAGE_NO_SPACE == 7);

    /* query before any header */
    rc = pdmp3_damage_getformat(s, &rate, &ch);
    TASK_CHECK(rc == PDMP3_DAMAGE_NEED_MORE);
    TASK_CHECK(rate == -1 && ch == 99);

    /* zero-length feed succeeds without touching data */
    TASK_CHECK(pdmp3_damage_feed(s, NULL, NULL, 0) == PDMP3_DAMAGE_OK);
    /* nonzero bytes with NULL data rejected */
    TASK_CHECK(pdmp3_damage_feed(s, NULL, NULL, 4) == PDMP3_DAMAGE_ERR);

    /* zero-capacity read: OK, done=0, no advance */
    {
        int16_t dummy[4]; uint8_t dm[4];
        done = 99;
        rc = pdmp3_damage_read(s, dummy, dm, 0, &done);
        TASK_CHECK(rc == PDMP3_DAMAGE_OK);
        TASK_CHECK(done == 0);
        /* nonzero capacity needs both pointers */
        done = 0;
        TASK_CHECK(pdmp3_damage_read(s, NULL, dm, 8, &done) == PDMP3_DAMAGE_ERR);
        TASK_CHECK(pdmp3_damage_read(s, dummy, NULL, 8, &done) == PDMP3_DAMAGE_ERR);
    }

    /* feed a real header and query format without advancing decode */
    {
        fx_spec sp; fx_map maps[2];
        unsigned char hdr[2048];
        fx_spec_default(&sp, 2, 0);
        size_t len = fx_build_sequence(hdr, sizeof(hdr), &sp, 1, maps);
        TASK_CHECK(len > 4);
        TASK_CHECK(pdmp3_damage_feed(s, hdr, NULL, 4) == PDMP3_DAMAGE_OK);
        rc = pdmp3_damage_getformat(s, &rate, &ch);
        TASK_CHECK(rc == PDMP3_DAMAGE_OK);
        TASK_CHECK(rate == 44100 && ch == 2);
        /* getformat is a query: reading still needs the rest of the frame */
        {
            int16_t out[16]; uint8_t mk[16]; done = 0;
            rc = pdmp3_damage_read(s, out, mk, 16, &done);
            TASK_CHECK(rc == PDMP3_DAMAGE_NEED_MORE);
        }
    }

    /* finish idempotent; no feed after finish */
    TASK_CHECK(pdmp3_damage_finish(s) == PDMP3_DAMAGE_OK);
    TASK_CHECK(pdmp3_damage_finish(s) == PDMP3_DAMAGE_OK);
    TASK_CHECK(pdmp3_damage_feed(s, (const unsigned char *)"x", NULL, 1)
              == PDMP3_DAMAGE_ERR);
    pdmp3_damage_delete(s);
    pdmp3_damage_delete(NULL);

    /* NULL session entry points must not crash */
    TASK_CHECK(pdmp3_damage_feed(NULL, tc_stream, tc_known, 1) == PDMP3_DAMAGE_ERR);
    TASK_CHECK(pdmp3_damage_finish(NULL) == PDMP3_DAMAGE_ERR);
    TASK_CHECK(pdmp3_damage_getformat(NULL, &rate, &ch) == PDMP3_DAMAGE_ERR);
    TASK_CHECK(pdmp3_damage_read(NULL, tc_pcm, tc_mask, 1, &done) == PDMP3_DAMAGE_ERR);
    return 0;
}

static int case_validity_no_space(void) {
    pdmp3_damage_session *s = pdmp3_damage_new();
    unsigned char big[20000];
    int rc;
    memset(big, 0xAA, sizeof(big));
    TASK_CHECK(s != NULL);
    /* ring accepts at most INBUF_SIZE-1 unconsumed bytes */
    rc = pdmp3_damage_feed(s, big, NULL, sizeof(big));
    TASK_CHECK(rc == PDMP3_DAMAGE_NO_SPACE);
    /* rejected chunk copied nothing: format still unknown */
    {
        long rate = 0; unsigned ch = 0;
        TASK_CHECK(pdmp3_damage_getformat(s, &rate, &ch) == PDMP3_DAMAGE_NEED_MORE);
    }
    /* a properly chunked real stream then decodes completely */
    {
        fx_spec sp[4]; fx_map maps[4];
        size_t len;
        tc_opt opt = {1024, 256, 1};
        size_t frames = 0; int term = 0;
        for (unsigned i = 0; i < 4; i++) {
            fx_spec_default(&sp[i], 2, 0);
            sp[i].seed = 5 + i;
        }
        len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 4, maps);
        TASK_CHECK(len > 0);
        TASK_CHECK(tc_drive(tc_stream, NULL, len, 2, &opt, tc_pcm, tc_mask,
                            TC_FRAMES, &frames, &term) == 0);
        TASK_CHECK(term == PDMP3_DAMAGE_END);
        TASK_CHECK(frames == 4u * 1152u);
    }
    pdmp3_damage_delete(s);
    return 0;
}

static int case_validity_mask_copy_and_null(void) {
    fx_spec sp[3]; fx_map maps[3];
    size_t len;
    tc_opt opt = {0, 576, 1};
    size_t f1 = 0, f2 = 0; int t1 = 0, t2 = 0;
    int16_t *p1 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *p2 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    uint8_t *m1 = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *m2 = (uint8_t *)malloc(TC_FRAMES);
    TASK_CHECK(p1 && p2 && m1 && m2);
    for (unsigned i = 0; i < 3; i++) { fx_spec_default(&sp[i], 2, 0); sp[i].seed = 7 + i; sp[i].pairs = 4; }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 3, maps);
    TASK_CHECK(len > 0);

    /* explicit all-ones mask */
    memset(tc_known, 1, len);
    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2, &opt, p1, m1, TC_FRAMES, &f1, &t1) == 0);
    /* NULL mask */
    TASK_CHECK(tc_drive(tc_stream, NULL, len, 2, &opt, p2, m2, TC_FRAMES, &f2, &t2) == 0);
    TASK_CHECK(t1 == PDMP3_DAMAGE_END && t2 == PDMP3_DAMAGE_END);
    TASK_CHECK(f1 == 3u * 1152u && f2 == f1);
    TASK_CHECK(tc_count_diffs(p1, p2, f1 * 2, NULL) == 0);
    TASK_CHECK(memcmp(m1, m2, f1) == 0);

    /* caller mutation after feed must not affect the session: feed into a
     * session manually, then overwrite the source buffers. */
    {
        pdmp3_damage_session *s = pdmp3_damage_new();
        unsigned char *src = (unsigned char *)malloc(len);
        unsigned char *km = (unsigned char *)malloc(len);
        size_t nf = 0; int term = 0;
        TASK_CHECK(src && km && s);
        memcpy(src, tc_stream, len);
        memset(km, 1, len);
        TASK_CHECK(pdmp3_damage_feed(s, src, km, len) == PDMP3_DAMAGE_OK);
        memset(src, 0xCC, len);
        memset(km, 0, len);
        pdmp3_damage_finish(s);
        for (;;) {
            size_t dn = 0;
            int rc = pdmp3_damage_read(s, tc_pcm + 2 * nf, tc_mask + nf, 576, &dn);
            nf += dn;
            if (rc == PDMP3_DAMAGE_END) { term = 1; break; }
            TASK_CHECK(rc == PDMP3_DAMAGE_OK);
        }
        TASK_CHECK(term == 1 && nf == 3u * 1152u);
        TASK_CHECK(tc_count_diffs(tc_pcm, p1, nf * 2, NULL) == 0);
        pdmp3_damage_delete(s);
        free(src); free(km);
    }
    free(p1); free(p2); free(m1); free(m2);
    return 0;
}

static int case_validity_eof_conventions(void) {
    fx_spec sp[4]; fx_map maps[4];
    size_t len;
    tc_opt opt = {1, 1, 1}; /* maximally fragmented */
    size_t frames = 0; int term = 0;
    for (unsigned i = 0; i < 4; i++) { fx_spec_default(&sp[i], 2, 0); sp[i].seed = 11 + i; }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 4, maps);
    TASK_CHECK(len > 0);

    /* clean EOF: exactly 4 complete frames then END */
    TASK_CHECK(tc_drive(tc_stream, NULL, len, 2, &opt, tc_pcm, tc_mask,
                        TC_FRAMES, &frames, &term) == 0);
    TASK_CHECK(term == PDMP3_DAMAGE_END);
    TASK_CHECK(frames == 4u * 1152u);
    for (size_t i = 0; i < frames; i++) TASK_CHECK(tc_mask[i] == 0);

    /* truncated trailing frame: 7 bytes of a new valid frame prefix */
    {
        unsigned char trunc[TC_STREAM_CAP];
        unsigned char hb[2048];
        fx_spec one; fx_map om[2];
        size_t tlen = len;
        size_t fl;
        memcpy(trunc, tc_stream, len);
        fx_spec_default(&one, 2, 0);
        fl = fx_build_sequence(hb, sizeof(hb), &one, 1, om);
        TASK_CHECK(fl > 7);
        memcpy(trunc + tlen, hb, 7);
        tlen += 7;
        frames = 0; term = 0;
        TASK_CHECK(tc_drive(trunc, NULL, tlen, 2,
                             &(tc_opt){64, 128, 1}, tc_pcm, tc_mask, TC_FRAMES,
                             &frames, &term) == 0);
        /* all four complete frames drained (4608 frames), then ERR */
        TASK_CHECK(frames == 4u * 1152u);
        TASK_CHECK(term == PDMP3_DAMAGE_ERR);
    }

    /* only 2 trailing bytes (< header) also truncates after drain */
    {
        unsigned char trunc[TC_STREAM_CAP];
        memcpy(trunc, tc_stream, len);
        trunc[len] = 0xFF; trunc[len + 1] = 0xFB;
        frames = 0; term = 0;
        TASK_CHECK(tc_drive(trunc, NULL, len + 2, 2, &(tc_opt){0, 576, 1},
                             tc_pcm, tc_mask, TC_FRAMES, &frames, &term) == 0);
        TASK_CHECK(frames == 4u * 1152u);
        TASK_CHECK(term == PDMP3_DAMAGE_ERR);
    }

    /* partial input without finish -> NEED_MORE, not END/ERR */
    {
        frames = 0; term = 0;
        TASK_CHECK(tc_drive(tc_stream, NULL, len - 20, 2, &(tc_opt){0, 576, 0},
                             tc_pcm, tc_mask, TC_FRAMES, &frames, &term) == 0);
        TASK_CHECK(term == PDMP3_DAMAGE_NEED_MORE);
    }
    return 0;
}

/* The result must not depend on the arbitrary values carried by bytes
 * marked unknown: overwrite the damaged byte with two different patterns
 * and compare PCM + masks against the original-bytes run. */
static int case_validity_unknown_byte_values(void) {
    fx_spec sp[4]; fx_map maps[4];
    size_t len, mo;
    uint8_t exp[8];
    int16_t *p0 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *p1 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *p2 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    uint8_t *m0 = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *m1 = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *m2 = (uint8_t *)malloc(TC_FRAMES);
    unsigned char *bA, *bB;
    size_t f0 = 0, f1 = 0, f2 = 0; int t0 = 0, t1 = 0, t2 = 0;
    TASK_CHECK(p0 && p1 && p2 && m0 && m1 && m2);
    bA = (unsigned char *)malloc(TC_STREAM_CAP);
    bB = (unsigned char *)malloc(TC_STREAM_CAP);
    TASK_CHECK(bA && bB);
    for (unsigned i = 0; i < 4; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].pairs = 6;
        sp[i].seed = 1300 + i;
        sp[i].global_gain = 235;
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 4, maps);
    TASK_CHECK(len > 0);
    memset(tc_known, 1, len);
    {
        unsigned i = 2, k = 2; /* frame2 gr1 L, exclusive Huffman byte */
        unsigned long long mid = maps[i].span_bit[k] + maps[i].span_len[k] / 2;
        unsigned long long tb = mid >> 3;
        tc_mark_tape_bytes(tc_known, maps, 4, 8ULL * tb, 8ULL * tb + 8);
        mo = fx_tape_to_file(maps, 4, tb);
        TASK_CHECK(mo != (size_t)-1 && tc_known[mo] == 0);
        tc_oracle_masks(sp, maps, 4, tc_known, exp);
        TASK_CHECK(exp[2 * 2 + 1] == PDMP3_DAMAGE_MASK_L);
        for (unsigned g = 0; g < 8; g++)
            if (g != 2 * 2 + 1) TASK_CHECK(exp[g] == 0);
    }
    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                        &(tc_opt){0, 576, 1}, p0, m0, TC_FRAMES, &f0, &t0) == 0);
    memcpy(bA, tc_stream, len);
    memcpy(bB, tc_stream, len);
    bA[mo] = 0x00;
    bB[mo] = 0xFF;
    TASK_CHECK(tc_drive(bA, tc_known, len, 2,
                        &(tc_opt){17, 33, 1}, p1, m1, TC_FRAMES, &f1, &t1) == 0);
    TASK_CHECK(tc_drive(bB, tc_known, len, 2,
                        &(tc_opt){1, 1, 1}, p2, m2, TC_FRAMES, &f2, &t2) == 0);
    TASK_CHECK(t0 == PDMP3_DAMAGE_END && t1 == PDMP3_DAMAGE_END && t2 == PDMP3_DAMAGE_END);
    TASK_CHECK(f0 == 4u * 1152u && f1 == f0 && f2 == f0);
    TASK_CHECK(tc_count_diffs(p0, p1, f0 * 2, NULL) == 0);
    TASK_CHECK(tc_count_diffs(p0, p2, f0 * 2, NULL) == 0);
    TASK_CHECK(tc_count_diffs(p1, p2, f0 * 2, NULL) == 0);
    TASK_CHECK(memcmp(m0, m1, f0) == 0);
    TASK_CHECK(memcmp(m0, m2, f0) == 0);
    TASK_CHECK(tc_masks_match(m0, exp, 4) == 0);
    free(p0); free(p1); free(p2); free(m0); free(m1); free(m2);
    free(bA); free(bB);
    return 0;
}

/* ------------------------------------------------------------------ */
/* synthesis group                                                     */
/* ------------------------------------------------------------------ */

static int case_synthesis_trusted_matches_production(void) {
    /* One descriptor per required real-material configuration. */
    struct { const char *name; unsigned n; unsigned ch; int mono;
             unsigned mode; unsigned mode_ext; unsigned rate;
             int windows; /* 0 long, 1 all-short/mixed per mixed flag, 2 cycle */
             int mixed; int scfsi; unsigned sfc; unsigned pairs; } cfgs[] = {
        {"long-vbr-crc-pad", 6, 2, 0, 0, 0, 0, 0, 0, 0, 0, 3},
        {"short-blocks",      4, 2, 0, 0, 0, 0, 1, 0, 0, 0, 2},
        {"mixed-blocks",       4, 2, 0, 0, 0, 0, 1, 1, 0, 0, 2},
        {"window-cycle",      8, 2, 0, 0, 0, 0, 2, 0, 0, 0, 2},
        {"joint-ms",          4, 2, 0, 1, 2, 0, 0, 0, 0, 0, 3},
        {"joint-intensity",   4, 2, 0, 1, 1, 0, 0, 0, 0, 0, 2},
        {"joint-both",        4, 2, 0, 1, 3, 0, 0, 0, 0, 0, 2},
        {"dual-channel",      4, 2, 0, 2, 0, 0, 0, 0, 0, 0, 2},
        {"mono",              6, 1, 1, 3, 0, 0, 0, 0, 0, 0, 3},
        {"scfsi-reuse",       3, 2, 0, 0, 0, 0, 0, 0, 1, 4, 2},
        {"rate-48k",          3, 2, 0, 0, 0, 1, 0, 0, 0, 0, 2},
        {"rate-32k-mono",     3, 1, 1, 3, 0, 2, 0, 0, 0, 0, 2},
    };
    for (unsigned ci = 0; ci < sizeof(cfgs) / sizeof(cfgs[0]); ci++) {
        fx_spec sp[8];
        const char *nm = cfgs[ci].name;
        unsigned n = cfgs[ci].n;
        TASK_CHECK(n <= 8);
        for (unsigned i = 0; i < n; i++) {
            fx_spec_default(&sp[i], cfgs[ci].ch, cfgs[ci].mode);
            sp[i].mode_ext = cfgs[ci].mode_ext;
            sp[i].rate_index = cfgs[ci].rate;
            sp[i].sfc = cfgs[ci].sfc;
            sp[i].pairs = cfgs[ci].pairs;
            sp[i].seed = 100 + ci * 17 + i;
            sp[i].global_gain = 225;
            if (!cfgs[ci].mono) {
                sp[i].bitrate_index = (unsigned[]){9, 7, 5, 14, 8, 11, 10, 6}[i % 8];
                sp[i].padding = i & 1u;
                sp[i].crc = i % 2u;
            } else {
                sp[i].bitrate_index = (unsigned[]){9, 8, 7, 6, 5, 4}[i % 6];
                sp[i].crc = i & 1u;
            }
            if (cfgs[ci].windows == 1) {
                for (unsigned g = 0; g < 2; g++)
                    for (unsigned c = 0; c < cfgs[ci].ch; c++) {
                        sp[i].win[g][c] = 2;
                        sp[i].mixed[g][c] = cfgs[ci].mixed;
                    }
            } else if (cfgs[ci].windows == 2) {
                unsigned bt = (unsigned[]){0, 1, 2, 3}[i % 4];
                for (unsigned g = 0; g < 2; g++)
                    for (unsigned c = 0; c < cfgs[ci].ch; c++) {
                        sp[i].win[g][c] = bt;
                        if (bt == 2) sp[i].mixed[g][c] = i & 1u;
                    }
            }
            if (cfgs[ci].scfsi) {
                sp[i].sf_value = 2;
                sp[i].scfsi[0][0] = 1;
                sp[i].scfsi[1][2] = 1;
            }
        }
        TASK_CHECK(tc_trusted_battery_one(nm, sp, n, cfgs[ci].ch) == 0);
    }
    return 0;
}

/* One isolated span damaged in ordinary stereo: exactly one channel of
 * one granule suppressed; the untouched channel is sample-identical to
 * the production reference, and the suppressed block keeps a loud tail. */
static int case_synthesis_single_span_channel(void) {
    fx_spec sp[6]; fx_map maps[6];
    size_t len;
    uint8_t exp[2 * 6];
    size_t frames = 0; int term = 0;
    int16_t *ref = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    TASK_CHECK(ref != NULL);
    for (unsigned i = 0; i < 6; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].pairs = 6;          /* 30-bit Huffman region, easy byte isolation */
        sp[i].seed = 200 + i;
        sp[i].global_gain = 235;
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 6, maps);
    TASK_CHECK(len > 0);
    memset(tc_known, 1, len);

    /* Damage one exclusive middle byte of frame 3 / span k=2
     * (gr1, ch0 = L). Pick a byte strictly inside the Huffman region. */
    unsigned i = 3, k = 2;
    unsigned long long midbit = maps[i].span_bit[k] + maps[i].span_len[k] / 2;
    unsigned long long b = midbit >> 3;
    tc_mark_tape_bytes(tc_known, maps, 6, 8ULL * b, 8ULL * b + 8);
    {
        size_t off = fx_tape_to_file(maps, 6, b);
        TASK_CHECK(off != (size_t)-1 && tc_known[off] == 0);
    }
    tc_oracle_masks(sp, maps, 6, tc_known, exp);
    /* literal contract expectation: only frame3 gr1 L */
    TASK_CHECK(exp[2 * 3 + 0] == 0x00); /* frame3 gr0 */
    TASK_CHECK(exp[2 * 3 + 1] == PDMP3_DAMAGE_MASK_L); /* frame3 gr1 */
    for (unsigned g = 0; g < 12; g++)
        if (g == 2 * 3 + 1) TASK_CHECK(exp[g] == 0x1);
        else TASK_CHECK(exp[g] == 0x0);

    {
        tc_opt opt = {1, 1, 1};
        TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2, &opt,
                            tc_pcm, tc_mask, TC_FRAMES, &frames, &term) == 0);
        TASK_CHECK(term == PDMP3_DAMAGE_END && frames == 6u * 1152u);
        TASK_CHECK(tc_masks_match(tc_mask, exp, 6) == 0);
    }
    /* reference of the undamaged bytes */
    {
        size_t rs = tc_reference(tc_stream, len, 6, 2, ref);
        TASK_CHECK(rs == 6u * 1152u * 2u);
        /* R channel (index +1) is completely untouched: mode 0 stereo has
         * no cross-channel processing and ch1 history is independent. */
        for (size_t f = 0; f < 6u * 1152u; f++)
            TASK_CHECK(tc_pcm[2 * f + 1] == ref[2 * f + 1]);
        /* L samples before the damaged granule (block 7 starts at frame
         * 7*576) are identical too. */
        for (size_t f = 0; f < 7u * 576u; f++)
            TASK_CHECK(tc_pcm[2 * f] == ref[2 * f]);
        /* the suppressed L block still carries a strong old tail */
        {
            long tail = tc_granule_energy(tc_pcm, 2, (size_t)(2 * 3 + 1) * 576, 0);
            long clean = tc_granule_energy(ref, 2, (size_t)(2 * 3 + 1) * 576, 0);
            printf("  single-span tail L energy=%ld clean=%ld\n", tail, clean);
            TASK_CHECK(tail > 200000);
            TASK_CHECK(tail > clean / 20);
            unsigned nz = 0;
            for (unsigned j = 0; j < 576; j++)
                if (tc_pcm[2 * ((size_t)(2 * 3 + 1) * 576 + j)] != 0) nz++;
            TASK_CHECK(nz > 400);
        }
    }
    free(ref);
    return 0;
}

/* Huffman-suffix damage with known SCFSI source must NOT propagate;
 * damage to the reused scalefactor group itself MUST propagate. */
static int case_synthesis_scfsi_huff_vs_sf(void) {
    fx_spec sp[4]; fx_map maps[4];
    size_t len;
    uint8_t expA[8], expB[8];
    int16_t *pcmA = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *pcmB = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    uint8_t *mA = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *mB = (uint8_t *)malloc(TC_FRAMES);
    size_t fA = 0, fB = 0; int tA = 0, tB = 0;
    TASK_CHECK(pcmA && pcmB && mA && mB);
    for (unsigned i = 0; i < 4; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].sfc = 4;            /* slen1=3 for groups 0,1 */
        sp[i].sf_value = 2;
        sp[i].pairs = 6;         /* long Huffman region for byte isolation */
        sp[i].seed = 300 + i;
        sp[i].global_gain = 230;
        sp[i].scfsi[0][0] = 1;    /* frame gr1 ch0 reuses gr0 ch0 group0 */
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 4, maps);
    TASK_CHECK(len > 0);

    /* damage frame i=1, gr0ch0 (k=0): exclusive byte deep in Huffman */
    {
        unsigned i = 1, k = 0;
        unsigned long long hmid = maps[i].huff_bit[k] + maps[i].huff_len[k] / 2;
        unsigned long long b = hmid >> 3;
        memset(tc_known, 1, len);
        tc_mark_tape_bytes(tc_known, maps, 4, 8ULL * b, 8ULL * b + 8);
        tc_oracle_masks(sp, maps, 4, tc_known, expA);
        TASK_CHECK(expA[2 * i + 0] == PDMP3_DAMAGE_MASK_L); /* gr0 L suppressed */
        TASK_CHECK(expA[2 * i + 1] == 0);                     /* gr1 keeps reused known SF */
        TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                            &(tc_opt){37, 7, 1}, pcmA, mA, TC_FRAMES, &fA, &tA) == 0);
        TASK_CHECK(tA == PDMP3_DAMAGE_END && fA == 4u * 1152u);
        TASK_CHECK(tc_masks_match(mA, expA, 4) == 0);
        /* gr1 L (block 2*i+1=3) decodes real new spectrum with reused SF */
        {
            long e = tc_granule_energy(pcmA, 2, 3 * 576u, 0);
            printf("  scfsi-huff gr1L energy=%ld mask=%02x\n", e, mA[3 * 576]);
            TASK_CHECK(mA[3 * 576] == 0);
            TASK_CHECK(e > 500000);
        }
        /* suppressed gr0 L still has tail */
        TASK_CHECK(tc_granule_energy(pcmA, 2, 2 * 576u, 0) > 100000);
    }

    /* damage the reused source scalefactor group (gr0ch0 group0) */
    {
        unsigned i = 1, k0 = 0, g = 0;
        memset(tc_known, 1, len);
        tc_mark_tape_bytes(tc_known, maps, 4,
                          maps[i].sf_bit[k0][g],
                          maps[i].sf_bit[k0][g] + maps[i].sf_len[k0][g]);
        /* also cover the rest of the bytes the (non-byte-aligned) group
         * intersects: mark the full overlapped bytes via span helper on
         * the group range is already byte-intersection based. */
        tc_oracle_masks(sp, maps, 4, tc_known, expB);
        printf("  scfsi-sf masks frame1 gr0=%02x gr1=%02x\n",
               expB[2 * 1], expB[2 * 1 + 1]);
        TASK_CHECK(expB[2 * 1 + 0] == PDMP3_DAMAGE_MASK_L);
        TASK_CHECK(expB[2 * 1 + 1] == PDMP3_DAMAGE_MASK_L); /* propagation */
        TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                            &(tc_opt){1, 1, 1}, pcmB, mB, TC_FRAMES, &fB, &tB) == 0);
        TASK_CHECK(tB == PDMP3_DAMAGE_END && fB == 4u * 1152u);
        TASK_CHECK(tc_masks_match(mB, expB, 4) == 0);
        /* propagated gr1 L is cancelled but keeps a tail */
        {
            long e = tc_granule_energy(pcmB, 2, 3 * 576u, 0);
            unsigned nz = 0;
            for (unsigned j = 0; j < 576; j++)
                if (pcmB[2 * (3 * 576u + j)] != 0) nz++;
            printf("  scfsi-sf propagated gr1L energy=%ld nz=%u mask=%02x\n",
                   e, nz, mB[3 * 576]);
            TASK_CHECK(mB[3 * 576] == PDMP3_DAMAGE_MASK_L);
            TASK_CHECK(e > 100000 && nz > 300);
        }
        /* the two damage distinctions must change the gr1 audio */
        TASK_CHECK(tc_count_diffs(pcmA + 2 * 3 * 576u,
                                  pcmB + 2 * 3 * 576u, 576 * 2, NULL) > 0);
    }
    free(pcmA); free(pcmB); free(mA); free(mB);
    return 0;
}

static int case_synthesis_ancillary_ignored(void) {
    fx_spec sp[4]; fx_map maps[4];
    size_t len;
    uint8_t exp[8];
    size_t f1 = 0, f2 = 0; int t1 = 0, t2 = 0;
    int16_t *p1 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *p2 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    uint8_t *m1 = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *m2 = (uint8_t *)malloc(TC_FRAMES);
    int16_t *ref = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    TASK_CHECK(p1 && p2 && m1 && m2 && ref);
    for (unsigned i = 0; i < 4; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].bitrate_index = 14; /* 320k: large slots, lots of ancillary */
        sp[i].pairs = 2;
        sp[i].seed = 400 + i;
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 4, maps);
    TASK_CHECK(len > 0);
    memset(tc_known, 1, len);
    /* mark the last 16 slot bytes of frame 1 as unknown ancillary */
    {
        unsigned i = 1;
        unsigned long long ab0 = (unsigned long long)maps[i].C + maps[i].S - 16;
        unsigned long long ab1 = (unsigned long long)maps[i].C + maps[i].S;
        tc_mark_tape_bytes(tc_known, maps, 4, 8 * ab0, 8 * ab1);
        for (unsigned b = 0; b < 16; b++) {
            size_t off = fx_tape_to_file(maps, 4, ab0 + b);
            TASK_CHECK(off != (size_t)-1 && tc_known[off] == 0);
        }
        tc_oracle_masks(sp, maps, 4, tc_known, exp);
        for (unsigned g = 0; g < 8; g++) TASK_CHECK(exp[g] == 0);
    }
    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                        &(tc_opt){4096, 576, 1}, p1, m1, TC_FRAMES, &f1, &t1) == 0);
    TASK_CHECK(t1 == PDMP3_DAMAGE_END && f1 == 4u * 1152u);
    TASK_CHECK(tc_masks_match(m1, exp, 4) == 0);
    /* ancillary damage with the original zero bytes still matches the
     * production decode sample-for-sample */
    {
        size_t rs = tc_reference(tc_stream, len, 4, 2, ref);
        TASK_CHECK(rs == 4u * 1152u * 2u);
        TASK_CHECK(tc_count_diffs(ref, p1, rs, NULL) == 0);
    }
    /* overwrite the unknown ancillary bytes with garbage: output unchanged */
    {
        unsigned char garbage[TC_STREAM_CAP];
        memcpy(garbage, tc_stream, len);
        unsigned i = 1;
        for (unsigned b = 0; b < 16; b++) {
            size_t off = fx_tape_to_file(maps, 4,
                (unsigned long long)maps[i].C + maps[i].S - 16 + b);
            garbage[off] = (unsigned char)(0xA5 ^ b);
        }
        TASK_CHECK(tc_drive(garbage, tc_known, len, 2,
                            &(tc_opt){1024, 256, 1}, p2, m2, TC_FRAMES, &f2, &t2) == 0);
        TASK_CHECK(t2 == PDMP3_DAMAGE_END && f2 == f1);
        TASK_CHECK(tc_count_diffs(p1, p2, f1 * 2, NULL) == 0);
        TASK_CHECK(memcmp(m1, m2, f1) == 0);
    }
    free(p1); free(p2); free(m1); free(m2); free(ref);
    return 0;
}

static int case_synthesis_joint_stereo_dependency(void) {
    fx_spec sp[5]; fx_map maps[5];
    size_t len;
    uint8_t exp[10];
    size_t frames = 0; int term = 0;
    for (unsigned i = 0; i < 5; i++) {
        fx_spec_default(&sp[i], 2, 1);
        sp[i].mode_ext = 2;          /* M/S */
        sp[i].pairs = 5;
        sp[i].seed = 500 + i;
        sp[i].global_gain = 232;
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 5, maps);
    TASK_CHECK(len > 0);
    memset(tc_known, 1, len);
    /* damage one exclusive byte in frame2 / k=1 (gr0 R span) */
    {
        unsigned i = 2, k = 1;
        unsigned long long mid = maps[i].span_bit[k] + maps[i].span_len[k] / 2;
        unsigned long long b = mid >> 3;
        tc_mark_tape_bytes(tc_known, maps, 5, 8ULL * b, 8ULL * b + 8);
        tc_oracle_masks(sp, maps, 5, tc_known, exp);
        TASK_CHECK(exp[2 * i + 0] == 0x3); /* both channels of gr0 */
        TASK_CHECK(exp[2 * i + 1] == 0x0);
    }
    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                        &(tc_opt){1, 1, 1}, tc_pcm, tc_mask, TC_FRAMES,
                        &frames, &term) == 0);
    TASK_CHECK(term == PDMP3_DAMAGE_END && frames == 5u * 1152u);
    TASK_CHECK(tc_masks_match(tc_mask, exp, 5) == 0);
    /* the jointly cancelled granule still has tails on both channels */
    {
        size_t blk = (size_t)(2 * 2 + 0) * 576;
        long eL = tc_granule_energy(tc_pcm, 2, blk, 0);
        long eR = tc_granule_energy(tc_pcm, 2, blk, 1);
        unsigned nzL = 0, nzR = 0;
        for (unsigned j = 0; j < 576; j++) {
            if (tc_pcm[2 * (blk + j)] != 0) nzL++;
            if (tc_pcm[2 * (blk + j) + 1] != 0) nzR++;
        }
        printf("  joint granule mask=%02x eL=%ld eR=%ld nz=%u/%u\n",
               tc_mask[blk], eL, eR, nzL, nzR);
        TASK_CHECK(tc_mask[blk] == 0x3);
        TASK_CHECK(eL > 100000 && eR > 100000);
        TASK_CHECK(nzL > 300 && nzR > 300);
    }
    return 0;
}

/* Sustained steady tone: after cancelling one granule's new spectrum the
 * overlap/QMF tail must keep producing loud, continuous sound. */
static int case_synthesis_tail_continues(void) {
    fx_spec sp[8]; fx_map maps[8];
    size_t len;
    uint8_t exp[16];
    size_t frames = 0; int term = 0;
    int16_t *ref = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    TASK_CHECK(ref != NULL);
    /* identical specs every frame -> same steady low-frequency material */
    for (unsigned i = 0; i < 8; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].pairs = 6;
        sp[i].seed = 777;
        sp[i].global_gain = 238;
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 8, maps);
    TASK_CHECK(len > 0);
    memset(tc_known, 1, len);
    {
        unsigned i = 5, k = 2; /* frame5 gr1 L */
        unsigned long long mid = maps[i].span_bit[k] + maps[i].span_len[k] / 2;
        unsigned long long b = mid >> 3;
        tc_mark_tape_bytes(tc_known, maps, 8, 8ULL * b, 8ULL * b + 8);
        tc_oracle_masks(sp, maps, 8, tc_known, exp);
        TASK_CHECK(exp[2 * i + 1] == PDMP3_DAMAGE_MASK_L);
        for (unsigned g = 0; g < 16; g++)
            if (g != 2 * i + 1) TASK_CHECK(exp[g] == 0);
    }
    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                        &(tc_opt){64, 32, 1}, tc_pcm, tc_mask, TC_FRAMES,
                        &frames, &term) == 0);
    TASK_CHECK(term == PDMP3_DAMAGE_END && frames == 8u * 1152u);
    TASK_CHECK(tc_masks_match(tc_mask, exp, 8) == 0);
    {
        size_t blk = (size_t)(2 * 5 + 1) * 576; /* suppressed block 11 */
        long tail = tc_granule_energy(tc_pcm, 2, blk, 0);
        size_t rs = tc_reference(tc_stream, len, 8, 2, ref);
        long clean = tc_granule_energy(ref, 2, blk, 0);
        long prev = tc_granule_energy(tc_pcm, 2, blk - 576, 0);
        /* no zero run inside the suppressed block */
        unsigned maxzero = 0, run = 0;
        for (unsigned j = 0; j < 576; j++) {
            if (tc_pcm[2 * (blk + j)] == 0) { run++; if (run > maxzero) maxzero = run; }
            else run = 0;
        }
        printf("  tail block energy=%ld clean=%ld prev=%ld maxzero=%u\n",
               tail, clean, prev, maxzero);
        TASK_CHECK(rs == 8u * 1152u * 2u);
        TASK_CHECK(tail > 500000);                 /* loud old tail */
        TASK_CHECK(tail > clean / 5);             /* tail carries the tone */
        TASK_CHECK(prev > 500000);
        TASK_CHECK(maxzero < 32);                  /* not mute, no gap */
        /* boundary continuity: first 64 tail samples keep comparable level */
        {
            long head = 0, boundary_prev = 0;
            for (unsigned j = 0; j < 64; j++) {
                head += tc_abs16(tc_pcm[2 * (blk + j)]);
                boundary_prev += tc_abs16(tc_pcm[2 * (blk - 1 + j)]);
            }
            TASK_CHECK(head > boundary_prev / 10);
        }
    }
    free(ref);
    return 0;
}

/* ------------------------------------------------------------------ */
/* streaming group                                                     */
/* ------------------------------------------------------------------ */

static int case_streaming_fragmentation_equivalence(void) {
    fx_spec sp[10]; fx_map maps[10];
    size_t len;
    uint8_t exp[20];
    int16_t *o0 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *o1 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *o2 = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    uint8_t *m0 = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *m1 = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *m2 = (uint8_t *)malloc(TC_FRAMES);
    size_t f0 = 0, f1 = 0, f2 = 0; int t0 = 0, t1 = 0, t2 = 0;
    TASK_CHECK(o0 && o1 && o2 && m0 && m1 && m2);
    for (unsigned i = 0; i < 10; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].pairs = 5;
        sp[i].seed = 600 + i;
        sp[i].global_gain = 230;
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 10, maps);
    TASK_CHECK(len > 0);
    memset(tc_known, 1, len);
    /* a burst of three damaged spans in frames 3..5 */
    for (unsigned i = 3; i <= 5; i++) {
        unsigned k = (i == 4) ? 1 : 2;
        unsigned long long mid = maps[i].span_bit[k] + maps[i].span_len[k] / 2;
        unsigned long long b = mid >> 3;
        tc_mark_tape_bytes(tc_known, maps, 10, 8ULL * b, 8ULL * b + 8);
    }
    tc_oracle_masks(sp, maps, 10, tc_known, exp);

    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                        &(tc_opt){0, 576, 1}, o0, m0, TC_FRAMES, &f0, &t0) == 0);
    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                        &(tc_opt){1, 1, 1}, o1, m1, TC_FRAMES, &f1, &t1) == 0);
    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                        &(tc_opt){37, 7, 1}, o2, m2, TC_FRAMES, &f2, &t2) == 0);
    TASK_CHECK(t0 == PDMP3_DAMAGE_END && t1 == PDMP3_DAMAGE_END && t2 == PDMP3_DAMAGE_END);
    TASK_CHECK(f0 == 10u * 1152u && f1 == f0 && f2 == f0);
    TASK_CHECK(tc_count_diffs(o0, o1, f0 * 2, NULL) == 0);
    TASK_CHECK(tc_count_diffs(o0, o2, f0 * 2, NULL) == 0);
    TASK_CHECK(memcmp(m0, m1, f0) == 0);
    TASK_CHECK(memcmp(m0, m2, f0) == 0);
    TASK_CHECK(tc_masks_match(m0, exp, 10) == 0);
    free(o0); free(o1); free(o2); free(m0); free(m1); free(m2);
    return 0;
}

static int case_streaming_loss_burst_recovery(void) {
    fx_spec sp[10]; fx_map maps[10];
    size_t len;
    uint8_t exp[20];
    size_t frames = 0; int term = 0;
    for (unsigned i = 0; i < 10; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].pairs = 6;
        sp[i].seed = 800 + i;
        sp[i].global_gain = 236;
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 10, maps);
    TASK_CHECK(len > 0);
    memset(tc_known, 1, len);
    for (unsigned i = 3; i <= 5; i++) {
        unsigned k = (i & 1) ? 0 : 2;
        unsigned long long mid = maps[i].span_bit[k] + maps[i].span_len[k] / 2;
        unsigned long long b = mid >> 3;
        tc_mark_tape_bytes(tc_known, maps, 10, 8ULL * b, 8ULL * b + 8);
    }
    tc_oracle_masks(sp, maps, 10, tc_known, exp);
    TASK_CHECK(tc_drive(tc_stream, tc_known, len, 2,
                        &(tc_opt){13, 5, 1}, tc_pcm, tc_mask, TC_FRAMES,
                        &frames, &term) == 0);
    TASK_CHECK(term == PDMP3_DAMAGE_END && frames == 10u * 1152u);
    TASK_CHECK(tc_masks_match(tc_mask, exp, 10) == 0);
    /* masks return to fully trusted after the burst (frames 6..9) */
    for (unsigned i = 6; i < 10; i++)
        for (unsigned gr = 0; gr < 2; gr++)
            TASK_CHECK(tc_mask[(2 * i + gr) * 576] == 0);
    /* recovered audio is healthy and loud on both channels */
    for (unsigned i = 6; i < 10; i++) {
        size_t blk = (size_t)(2 * i) * 576;
        TASK_CHECK(tc_granule_energy(tc_pcm, 2, blk, 0) > 200000);
        TASK_CHECK(tc_granule_energy(tc_pcm, 2, blk, 1) > 200000);
    }
    /* damaged blocks still produced output (no length loss) */
    for (unsigned g = 6; g <= 11; g++)
        TASK_CHECK(tc_granule_energy(tc_pcm, 2, (size_t)g * 576, 0) > 50000);
    return 0;
}

static int case_streaming_interleaved_sessions(void) {
    /* Stream A: stereo with one isolated damage. Stream B: mono clean. */
    fx_spec sa[6], sb[5]; fx_map ma[6], mb[5];
    size_t lenA, lenB;
    uint8_t expA[12];
    int16_t *aStand = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *bStand = (int16_t *)malloc(TC_FRAMES * sizeof(int16_t));
    int16_t *aInt = (int16_t *)malloc(TC_FRAMES * 2 * sizeof(int16_t));
    int16_t *bInt = (int16_t *)malloc(TC_FRAMES * sizeof(int16_t));
    uint8_t *mA = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *mB = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *mAi = (uint8_t *)malloc(TC_FRAMES);
    uint8_t *mBi = (uint8_t *)malloc(TC_FRAMES);
    size_t fA = 0, fB = 0, nA = 0, nB = 0;
    int tA = 0, tB = 0;
    pdmp3_damage_session *sA, *sB;
    size_t foA = 0, foB = 0;
    int finA = 0, finB = 0, endA = 0, endB = 0;
    TASK_CHECK(aStand && bStand && aInt && bInt && mA && mB && mAi && mBi);

    for (unsigned i = 0; i < 6; i++) {
        fx_spec_default(&sa[i], 2, 0);
        sa[i].pairs = 6; sa[i].seed = 900 + i; sa[i].global_gain = 234;
    }
    lenA = fx_build_sequence(tc_stream, sizeof(tc_stream), sa, 6, ma);
    TASK_CHECK(lenA > 0);
    memset(tc_known, 1, lenA);
    {
        unsigned i = 2, k = 1;
        unsigned long long mid = ma[i].span_bit[k] + ma[i].span_len[k] / 2;
        unsigned long long b = mid >> 3;
        tc_mark_tape_bytes(tc_known, ma, 6, 8ULL * b, 8ULL * b + 8);
        tc_oracle_masks(sa, ma, 6, tc_known, expA);
    }
    /* keep A bytes+mask in separate buffers (tc_stream is reused for B) */
    {
        unsigned char *dataA = (unsigned char *)malloc(lenA);
        unsigned char *knownA = (unsigned char *)malloc(lenA);
        TASK_CHECK(dataA && knownA);
        memcpy(dataA, tc_stream, lenA);
        memcpy(knownA, tc_known, lenA);
        TASK_CHECK(tc_drive(dataA, knownA, lenA, 2,
                            &(tc_opt){0, 576, 1}, aStand, mA, TC_FRAMES, &fA, &tA) == 0);
        TASK_CHECK(tA == PDMP3_DAMAGE_END && fA == 6u * 1152u);

        for (unsigned i = 0; i < 5; i++) {
            fx_spec_default(&sb[i], 1, 3);
            sb[i].bitrate_index = 8;
            sb[i].pairs = 4; sb[i].seed = 950 + i; sb[i].global_gain = 228;
        }
        lenB = fx_build_sequence(tc_stream, sizeof(tc_stream), sb, 5, mb);
        TASK_CHECK(lenB > 0);
        TASK_CHECK(tc_drive(tc_stream, NULL, lenB, 1,
                            &(tc_opt){0, 576, 1}, bStand, mB, TC_FRAMES, &fB, &tB) == 0);
        TASK_CHECK(tB == PDMP3_DAMAGE_END && fB == 5u * 1152u);

        /* ---- interleaved drive of two live sessions ---- */
        sA = pdmp3_damage_new(); sB = pdmp3_damage_new();
        TASK_CHECK(sA && sB);
        while (!endA || !endB) {
            if (!endA) {
                if (foA < lenA) {
                    size_t c = lenA - foA; if (c > 256) c = 256;
                    int rc = pdmp3_damage_feed(sA, dataA + foA, knownA + foA, c);
                    if (rc == PDMP3_DAMAGE_OK) foA += c;
                    else TASK_CHECK(rc == PDMP3_DAMAGE_NO_SPACE);
                } else if (!finA) {
                    TASK_CHECK(pdmp3_damage_finish(sA) == PDMP3_DAMAGE_OK);
                    finA = 1;
                }
                if (nA < TC_FRAMES) {
                    size_t dn = 0;
                    int rc = pdmp3_damage_read(sA, aInt + 2 * nA, mAi + nA, 64, &dn);
                    if (rc == PDMP3_DAMAGE_OK) nA += dn;
                    else if (rc == PDMP3_DAMAGE_END) endA = 1;
                    else if (rc == PDMP3_DAMAGE_NEED_MORE) { }
                    else TASK_CHECK(rc == PDMP3_DAMAGE_ERR);
                }
            }
            if (!endB) {
                if (foB < lenB) {
                    size_t c = lenB - foB; if (c > 128) c = 128;
                    int rc = pdmp3_damage_feed(sB, tc_stream + foB, NULL, c);
                    if (rc == PDMP3_DAMAGE_OK) foB += c;
                    else TASK_CHECK(rc == PDMP3_DAMAGE_NO_SPACE);
                } else if (!finB) {
                    TASK_CHECK(pdmp3_damage_finish(sB) == PDMP3_DAMAGE_OK);
                    finB = 1;
                }
                if (nB < TC_FRAMES) {
                    size_t dn = 0;
                    int rc = pdmp3_damage_read(sB, bInt + nB, mBi + nB, 64, &dn);
                    if (rc == PDMP3_DAMAGE_OK) nB += dn;
                    else if (rc == PDMP3_DAMAGE_END) endB = 1;
                    else if (rc == PDMP3_DAMAGE_NEED_MORE) { }
                    else TASK_CHECK(rc == PDMP3_DAMAGE_ERR);
                }
            }
        }
        pdmp3_damage_delete(sA); pdmp3_damage_delete(sB);
        TASK_CHECK(endA && endB);
        TASK_CHECK(nA == fA && nB == fB);
        TASK_CHECK(tc_count_diffs(aStand, aInt, fA * 2, NULL) == 0);
        TASK_CHECK(tc_count_diffs(bStand, bInt, fB, NULL) == 0);
        TASK_CHECK(memcmp(mA, mAi, fA) == 0);
        TASK_CHECK(memcmp(mB, mBi, fB) == 0);
        TASK_CHECK(tc_masks_match(mAi, expA, 6) == 0);
        free(dataA); free(knownA);
    }
    free(aStand); free(bStand); free(aInt); free(bInt);
    free(mA); free(mB); free(mAi); free(mBi);
    return 0;
}

static int case_streaming_long_run_cyclic_pool(void) {
    fx_spec sp[40]; fx_map maps[40];
    size_t len;
    size_t frames = 0; int term = 0;
    for (unsigned i = 0; i < 40; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].pairs = 4;
        sp[i].seed = 1200 + i;
        sp[i].global_gain = 228;
        sp[i].bitrate_index = (unsigned[]){9, 7, 11}[i % 3];
        sp[i].crc = i % 3 == 0;
    }
    len = fx_build_sequence(tc_stream, sizeof(tc_stream), sp, 40, maps);
    TASK_CHECK(len > 0);
    /* 1-byte feeds and 1-frame reads exercise every ring/pool wrap */
    TASK_CHECK(tc_drive(tc_stream, NULL, len, 2,
                        &(tc_opt){1, 1, 1}, tc_pcm, tc_mask, TC_FRAMES,
                        &frames, &term) == 0);
    TASK_CHECK(term == PDMP3_DAMAGE_END);
    TASK_CHECK(frames == 40u * 1152u);
    for (size_t i = 0; i < frames; i++) TASK_CHECK(tc_mask[i] == 0);
    /* real nonzero material throughout */
    TASK_CHECK(tc_granule_energy(tc_pcm, 2, 0, 0) > 100000);
    TASK_CHECK(tc_granule_energy(tc_pcm, 2, (size_t)(39 * 2 + 1) * 576, 1) > 100000);
    return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    {"validity", "api_contract",            case_validity_api},
    {"validity", "feed_no_space",          case_validity_no_space},
    {"validity", "mask_copy_null_known",   case_validity_mask_copy_and_null},
    {"validity", "eof_conventions",        case_validity_eof_conventions},
    {"validity", "unknown_byte_values",    case_validity_unknown_byte_values},

    {"synthesis", "trusted_matches_prod",  case_synthesis_trusted_matches_production},
    {"synthesis", "single_span_channel",   case_synthesis_single_span_channel},
    {"synthesis", "scfsi_huff_vs_sf",      case_synthesis_scfsi_huff_vs_sf},
    {"synthesis", "ancillary_ignored",     case_synthesis_ancillary_ignored},
    {"synthesis", "joint_stereo_dep",      case_synthesis_joint_stereo_dependency},
    {"synthesis", "tail_continues",        case_synthesis_tail_continues},

    {"streaming", "fragmentation_equiv",    case_streaming_fragmentation_equivalence},
    {"streaming", "loss_burst_recovery",   case_streaming_loss_burst_recovery},
    {"streaming", "interleaved_sessions",  case_streaming_interleaved_sessions},
    {"streaming", "long_run_cyclic_pool",  case_streaming_long_run_cyclic_pool},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
