/*
 * tta_recover.c
 *
 * TTA1 single-frame recovery path.
 *
 * The module never trusts the seek table: the table's physical size is fixed
 * solely by the header's total frame count ((F + 1) * 4 bytes after the
 * 22 byte header), while all table lengths and the table CRC are ignored.
 * Frame boundaries are recovered by independently re-parsing the Rice
 * bitstream of every source frame, checking the byte-alignment zero padding
 * and the trailing little-endian CRC32.
 *
 * Planning is a pure discovery stage over a caller supplied frame probe
 * (the real Rice/CRC probe below, or a test double via the internal seam).
 * Only after a unique suffix candidate has been established does the
 * official output stage run the production libtta decoder for the good
 * frames; the lost source frame is emitted as equal-length silence.
 */

#include "tta_recover.h"
#include "tta_recover_internal.h"
#include "libtta.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* CRC32 (identical polynomial/init to the TTA header/frame CRC)        */
/* ------------------------------------------------------------------ */

static uint32_t tr_crc_table[256];
static int tr_crc_table_ready;

static void tr_crc_init(void)
{
    uint32_t i, j, c;
    if (tr_crc_table_ready) return;
    for (i = 0; i < 256; ++i) {
        c = i;
        for (j = 0; j < 8; ++j)
            c = (c & 1u) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
        tr_crc_table[i] = c;
    }
    tr_crc_table_ready = 1;
}

uint32_t tr_crc32_bytes(const uint8_t *data, size_t len, uint32_t crc)
{
    size_t i;
    tr_crc_init();
    for (i = 0; i < len; ++i)
        crc = tr_crc_table[(crc ^ data[i]) & 0xffu] ^ (crc >> 8);
    return crc;
}

static uint32_t tr_rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t tr_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* 1u << n is undefined for n >= 32; the TTA mask table only reaches 32. */
static uint32_t tr_bit_mask(uint32_t n)
{
    return (n >= 32) ? 0xffffffffu : ((1u << n) - 1u);
}

/* Mirrors libtta bit_shift[i]: 2^i for i <= 31, then 0x80000000. */
static uint32_t tr_bit_shift(uint32_t i)
{
    return (i >= 32) ? 0x80000000u : (1u << i);
}

/* Mirrors libtta shift_16[k] == bit_shift[k + 4]. */
static uint32_t tr_shift_16(uint32_t k)
{
    return tr_bit_shift(k + 4);
}

uint32_t tr_expected_samples(const struct tr_geom *g, uint32_t frame_index)
{
    if (frame_index + 1 == g->frame_count)
        return g->last_samples;
    return g->std_samples;
}

/* ------------------------------------------------------------------ */
/* Header / geometry                                                   */
/* ------------------------------------------------------------------ */

int tr_read_geometry(FILE *input, struct tr_geom *g)
{
    uint8_t header[22];
    size_t got;
    off_t size;

    if (!input || !g)
        return TTA_RECOVER_INVALID;

    if (fseeko(input, 0, SEEK_SET) != 0)
        return TTA_RECOVER_IO;

    got = fread(header, 1, sizeof(header), input);
    if (got != sizeof(header)) {
        if (ferror(input))
            return TTA_RECOVER_IO;
        return TTA_RECOVER_FORMAT; /* truncated / not a TTA1 header */
    }

    if (memcmp(header, "TTA1", 4) != 0)
        return TTA_RECOVER_FORMAT;

    g->format  = tr_rd16(header + 4);
    g->nch     = tr_rd16(header + 6);
    g->bps     = tr_rd16(header + 8);
    g->rate    = tr_rd32(header + 10);
    g->samples = tr_rd32(header + 14);

    /* Header CRC covers the first 18 bytes, standard CRC32 xorout. */
    if ((tr_crc32_bytes(header, 18, 0xffffffffu) ^ 0xffffffffu) !=
        tr_rd32(header + 18))
        return TTA_RECOVER_FORMAT;

    /* Supported scope (no ID3/tags are handled; magic is checked at offset 0). */
    if (g->format != TTA_FORMAT_SIMPLE)
        return TTA_RECOVER_FORMAT;
    if (g->nch != 1 && g->nch != 2)
        return TTA_RECOVER_FORMAT;
    if (g->bps != 16 && g->bps != 24)
        return TTA_RECOVER_FORMAT;
    if (g->rate < 8000u || g->rate > 48000u)
        return TTA_RECOVER_FORMAT;
    if (g->samples == 0)
        return TTA_RECOVER_FORMAT;

    if (fseeko(input, 0, SEEK_END) != 0)
        return TTA_RECOVER_IO;
    size = ftello(input);
    if (size < 0)
        return TTA_RECOVER_IO;
    g->file_size = (uint64_t)size;
    if (fseeko(input, 0, SEEK_SET) != 0)
        return TTA_RECOVER_IO;

    g->depth = g->bps / 8u;
    g->std_samples = (uint32_t)((uint64_t)g->rate * 256u / 245u);
    {
        uint32_t rem = g->samples % g->std_samples;
        g->last_samples = rem ? rem : g->std_samples;
        g->frame_count = g->samples / g->std_samples + (rem ? 1u : 0u);
    }
    /* Physical seek table size is fixed by F alone: F lengths + table CRC. */
    g->body_off = 22u + (uint64_t)(g->frame_count + 1u) * 4u;

    if (g->body_off > g->file_size)
        return TTA_RECOVER_FORMAT;

    return TTA_RECOVER_OK;
}

/* ------------------------------------------------------------------ */
/* Strict independent frame probe                                      */
/*                                                                     */
/* The bit reader mirrors tta_decoder_get_value() exactly, but is
 * bounded and works over an ordinary FILE* (it never touches the
 * libtta FIFO or its zero-initialised tail assumptions).
 * ------------------------------------------------------------------ */

/*
 * Any legal TTA1 stream produced by the reference encoder keeps the Rice
 * parameters and unary runs far below these ceilings.  The bounds exist so
 * that adversarial garbage is rejected in bounded time instead of driving
 * the reference decoder's table indexing or int32 overflow.
 */
#define TR_K_MAX        30u
#define TR_UNARY_CAP    (1u << 20)

struct tr_rice_state {
    uint32_t k0;
    uint32_t k1;
    uint32_t sum0;
    uint32_t sum1;
};

struct tr_bit_reader {
    FILE *f;
    uint64_t byte_count; /* bytes fetched for the entropy stream (CRC-covered) */
    uint64_t bits;       /* Rice payload bits actually consumed */
    uint32_t crc;
    uint32_t bcache;
    uint32_t bcount;
    uint64_t *work;
    uint64_t work_cap;
    int budget_hit;
    int io_error;
};

static int tr_work_add(struct tr_bit_reader *r, uint64_t n)
{
    *r->work += n;
    if (*r->work > r->work_cap) {
        r->budget_hit = 1;
        return TR_PROBE_LIMIT;
    }
    return TR_PROBE_VALID;
}

/* Fetch one entropy byte; every fetched byte feeds the frame CRC. */
static int tr_br_byte(struct tr_bit_reader *r, uint8_t *out)
{
    int c = fgetc(r->f);
    if (c == EOF) {
        if (ferror(r->f))
            r->io_error = 1;
        return TR_PROBE_INVALID;
    }
    {
        uint8_t b = (uint8_t)c;
        r->byte_count++;
        r->crc = tr_crc_table[(r->crc ^ b) & 0xffu] ^ (r->crc >> 8);
        *out = b;
    }
    return TR_PROBE_VALID;
}

/*
 * Decode one Rice residual symbol for one channel, replicating the
 * reference adaptive state machine with wrap-safe uint32 arithmetic.
 * Returns TR_PROBE_VALID (0-ish via 1), TR_PROBE_INVALID on malformed
 * syntax/parameters/overflow, TR_PROBE_LIMIT or TR_PROBE_IO.
 */
static int tr_decode_symbol(struct tr_rice_state *rc, struct tr_bit_reader *r)
{
    uint64_t unary = 0;
    uint32_t k, level;
    uint8_t b;
    int rc_code;

    if (r->bcount > 32u)
        return TR_PROBE_INVALID;

    /*
     * Long-unary escape: when every cached valid bit is 1 (cache empty is
     * the bcount == 0 instance), account for those bits and load a fresh
     * byte; a run of 0xff bytes contributes eight ones each.
     */
    if ((r->bcache ^ tr_bit_mask(r->bcount)) == 0u) {
        uint32_t cached = r->bcount;
        unary += cached;
        r->bits += cached;
        if (tr_work_add(r, cached) == TR_PROBE_LIMIT)
            return TR_PROBE_LIMIT;

        rc_code = tr_br_byte(r, &b);
        if (rc_code != TR_PROBE_VALID)
            return r->io_error ? TR_PROBE_IO : TR_PROBE_INVALID;
        r->bcache = b;
        r->bcount = 8;

        while (r->bcache == 0xffu) {
            unary += 8;
            r->bits += 8;
            if (unary > TR_UNARY_CAP)
                return TR_PROBE_INVALID;
            if (tr_work_add(r, 8) == TR_PROBE_LIMIT)
                return TR_PROBE_LIMIT;
            rc_code = tr_br_byte(r, &b);
            if (rc_code != TR_PROBE_VALID)
                return r->io_error ? TR_PROBE_IO : TR_PROBE_INVALID;
            r->bcache = b;
            /* bcount stays 8: the whole byte was a run of ones. */
        }
    }

    /* Normal unary: count leading 1 bits, then consume the terminating 0. */
    for (;;) {
        if (r->bcount == 0u)
            return TR_PROBE_INVALID; /* terminator missing: truncated unary */
        if ((r->bcache & 1u) == 0u)
            break;
        unary++;
        r->bits++;
        if (unary > TR_UNARY_CAP)
            return TR_PROBE_INVALID;
        if (tr_work_add(r, 1) == TR_PROBE_LIMIT)
            return TR_PROBE_LIMIT;
        r->bcache >>= 1;
        r->bcount--;
    }
    /* Consume the terminating zero bit. */
    r->bcache >>= 1;
    r->bcount--;
    r->bits++;
    if (tr_work_add(r, 1) == TR_PROBE_LIMIT)
        return TR_PROBE_LIMIT;

    if (unary != 0) {
        level = 1;
        k = rc->k1;
        unary--;
    } else {
        level = 0;
        k = rc->k0;
    }

    if (k > TR_K_MAX)
        return TR_PROBE_INVALID; /* illegal Rice parameter growth */

    if (k != 0u) {
        uint32_t binary;
        while (r->bcount < k) {
            if (r->bcount > 31u)
                return TR_PROBE_INVALID;
            rc_code = tr_br_byte(r, &b);
            if (rc_code != TR_PROBE_VALID)
                return r->io_error ? TR_PROBE_IO : TR_PROBE_INVALID;
            r->bcache |= (uint32_t)b << r->bcount;
            r->bcount += 8u;
        }
        binary = r->bcache & tr_bit_mask(k);
        unary = (unary << k) + (uint64_t)binary;
        /* The reference accumulates into a TTAint32; reject overflow. */
        if (unary > 0xffffffffu)
            return TR_PROBE_INVALID;

        r->bcache >>= k;
        r->bcount -= k;
        r->bcache &= tr_bit_mask(r->bcount);
        r->bits += k;
        if (tr_work_add(r, k) == TR_PROBE_LIMIT)
            return TR_PROBE_LIMIT;
    }

    {
        uint32_t v = (uint32_t)unary;

        if (level) {
            rc->sum1 += v - (rc->sum1 >> 4);
            if (rc->k1 > 0 && rc->sum1 < tr_shift_16(rc->k1))
                rc->k1--;
            else if (rc->sum1 > tr_shift_16(rc->k1 + 1u))
                rc->k1++;
            if (rc->k1 > TR_K_MAX)
                return TR_PROBE_INVALID;
            /* Level-1 code had the k0 threshold subtracted by the encoder. */
            v += tr_bit_shift(rc->k0);
        }

        rc->sum0 += v - (rc->sum0 >> 4);
        if (rc->k0 > 0 && rc->sum0 < tr_shift_16(rc->k0))
            rc->k0--;
        else if (rc->sum0 > tr_shift_16(rc->k0 + 1u))
            rc->k0++;
        if (rc->k0 > TR_K_MAX)
            return TR_PROBE_INVALID;
    }

    /* One complete residual symbol. */
    if (tr_work_add(r, 1) == TR_PROBE_LIMIT)
        return TR_PROBE_LIMIT;

    return TR_PROBE_VALID;
}

int tr_real_probe_frame(void *ctx, FILE *input, const struct tr_geom *g,
                        uint32_t src_index, uint64_t start,
                        uint32_t exp_samples,
                        uint64_t *work, uint64_t work_cap,
                        struct tr_probe_result *result)
{
    struct tr_bit_reader rd;
    struct tr_rice_state rice[2];
    uint32_t channel, sample;
    uint8_t crc_bytes[4];
    uint32_t stored_crc, calc_crc;
    int rc;

    (void)ctx;
    (void)src_index;

    if (!input || !g || !work || !result || g->nch > 2u)
        return TR_PROBE_IO;
    tr_crc_init(); /* the probe feeds the table directly, independently of
                     * whether tr_read_geometry() ran first. */
    memset(result, 0, sizeof(*result));

    if (fseeko(input, (off_t)start, SEEK_SET) != 0) {
        result->reason = TR_REASON_TRUNC;
        return TR_PROBE_IO;
    }

    memset(&rd, 0, sizeof(rd));
    rd.f = input;
    rd.crc = 0xffffffffu;
    rd.work = work;
    rd.work_cap = work_cap;

    for (channel = 0; channel < g->nch; ++channel) {
        rice[channel].k0 = 10;
        rice[channel].k1 = 10;
        rice[channel].sum0 = tr_shift_16(10);
        rice[channel].sum1 = tr_shift_16(10);
    }

    /* Exactly exp_samples sample frames, nch interleaved symbols each. */
    for (sample = 0; sample < exp_samples; ++sample) {
        for (channel = 0; channel < g->nch; ++channel) {
            rc = tr_decode_symbol(&rice[channel], &rd);
            if (rc == TR_PROBE_LIMIT)
                return TR_PROBE_LIMIT;
            if (rc == TR_PROBE_IO) {
                result->reason = TR_REASON_TRUNC;
                return TR_PROBE_IO;
            }
            if (rc != TR_PROBE_VALID) {
                result->reason = TR_REASON_SYNTAX;
                return TR_PROBE_INVALID;
            }
        }
    }

    /*
     * Sub-byte remainder: the bits still cached after the last symbol are
     * the high-bit zero padding the encoder flushed before the CRC.
     */
    if (rd.bcount > 32u) {
        result->reason = TR_REASON_SYNTAX;
        return TR_PROBE_INVALID;
    }
    if (rd.bcount != 0u && (rd.bcache & tr_bit_mask(rd.bcount)) != 0u) {
        result->reason = TR_REASON_PADDING;
        return TR_PROBE_INVALID;
    }
    if (tr_work_add(&rd, rd.bcount) == TR_PROBE_LIMIT)
        return TR_PROBE_LIMIT;

    /* The following 4 bytes are the little-endian frame CRC32. */
    if (fread(crc_bytes, 1, sizeof(crc_bytes), input) != sizeof(crc_bytes)) {
        result->reason = TR_REASON_TRUNC;
        return TR_PROBE_INVALID;
    }
    stored_crc = tr_rd32(crc_bytes);
    calc_crc = rd.crc ^ 0xffffffffu;

    if (tr_work_add(&rd, 32) == TR_PROBE_LIMIT)
        return TR_PROBE_LIMIT;

    if (stored_crc != calc_crc) {
        result->reason = TR_REASON_CRC;
        return TR_PROBE_INVALID;
    }

    result->valid = 1;
    result->reason = TR_REASON_NONE;
    result->frame_bytes = rd.byte_count + 4u;
    result->next_off = start + rd.byte_count + 4u;
    result->coded_bits = rd.bits;
    return TR_PROBE_VALID;
}

/* ------------------------------------------------------------------ */
/* Planning                                                            */
/* ------------------------------------------------------------------ */

void tr_plan_free(struct tr_plan *plan)
{
    if (plan) {
        free(plan->slots);
        plan->slots = NULL;
    }
}

static int tr_probe_call(tr_probe_fn probe, void *ctx, FILE *input,
                         const struct tr_geom *g, uint32_t idx,
                         uint64_t start, uint32_t exp,
                         uint64_t *work, uint64_t cap,
                         struct tr_probe_result *res)
{
    int rc = probe(ctx, input, g, idx, start, exp, work, cap, res);
    if (rc == TR_PROBE_VALID && !res->valid)
        return TR_PROBE_INVALID;
    return rc;
}

int tr_plan_run(FILE *input, const struct tr_geom *g,
                const struct tta_recover_limits *limits,
                tr_probe_fn probe, void *probe_ctx,
                struct tr_plan *plan, struct tta_recover_report *report)
{
    uint64_t work = 0;
    uint64_t probes = 0;
    uint64_t off;
    uint32_t first_fail = g->frame_count;
    uint64_t b = 0;
    uint64_t hi, c, winner = 0;
    uint32_t candidates = 0;
    uint32_t i, j;
    struct tr_probe_result pr;
    int rc;

    if (!input || !g || !limits || !probe || !plan || !report)
        return TTA_RECOVER_INVALID;
    if (limits->scan_bytes < 1u || limits->scan_bytes > 1048576u ||
        limits->max_work == 0u)
        return TTA_RECOVER_INVALID;

    memset(plan, 0, sizeof(*plan));
    memset(report, 0, sizeof(*report));
    report->lost_frame = UINT64_MAX;

    plan->frame_count = g->frame_count;
    plan->lost_index = UINT32_MAX;
    plan->slots = (struct tr_slot *)calloc(g->frame_count, sizeof(struct tr_slot));
    if (!plan->slots)
        return TTA_RECOVER_NOMEM;

    off = g->body_off;

    /* Stage 1: strict sequential parse by source frame number. */
    for (i = 0; i < g->frame_count; ++i) {
        uint32_t exp = tr_expected_samples(g, i);
        memset(&pr, 0, sizeof(pr));
        rc = tr_probe_call(probe, probe_ctx, input, g, i, off, exp,
                            &work, limits->max_work, &pr);
        ++probes;
        report->probes = probes;
        report->work = work;

        if (rc == TR_PROBE_LIMIT)
            goto limit;
        if (rc == TR_PROBE_IO)
            goto io_error;
        if (rc == TR_PROBE_NOMEM || rc < 0)
            goto nomem;

        if (rc == TR_PROBE_VALID) {
            plan->slots[i].index = i;
            plan->slots[i].samples = exp;
            plan->slots[i].start = off;
            plan->slots[i].length = pr.frame_bytes;
            off = pr.next_off;
        } else {
            first_fail = i;
            b = off;
            break;
        }

        if (work > limits->max_work)
            goto limit;
    }

    /* Every source frame parsed: completeness means exact EOF. */
    if (first_fail == g->frame_count) {
        if (off != g->file_size) {
            tr_plan_free(plan);
            return TTA_RECOVER_FORMAT; /* trailing data / tags out of scope */
        }
        plan->kind = TR_PLAN_CLEAN;
        plan->lost_index = UINT32_MAX;
        plan->skipped_bytes = 0;
        report->samples_written = g->samples;
        report->lost_frames = 0;
        report->lost_frame = UINT64_MAX;
        report->skipped_bytes = 0;
        return TTA_RECOVER_OK;
    }

    /* The allowed loss is exactly one internal frame. */
    if (first_fail == 0u || first_fail + 1u >= g->frame_count) {
        tr_plan_free(plan);
        return TTA_RECOVER_NO_PATH;
    }

    /* Stage 2: enumerate every byte position after b in the scan window. */
    hi = g->file_size;
    if (limits->scan_bytes < hi - b)
        hi = b + limits->scan_bytes;

    c = b + 1u;
    for (;;) {
        uint64_t coff;
        int complete;

        if (c > hi)
            break;

        coff = c;
        complete = 1;

        /* Validate the whole remaining source suffix frame by frame. */
        for (j = first_fail + 1u; j < g->frame_count; ++j) {
            uint32_t exp = tr_expected_samples(g, j);
            memset(&pr, 0, sizeof(pr));
            rc = tr_probe_call(probe, probe_ctx, input, g, j, coff, exp,
                                &work, limits->max_work, &pr);
            ++probes;
            report->probes = probes;
            report->work = work;

            if (rc == TR_PROBE_LIMIT)
                goto limit;
            if (rc == TR_PROBE_IO)
                goto io_error;
            if (rc == TR_PROBE_NOMEM || rc < 0)
                goto nomem;

            if (rc != TR_PROBE_VALID) {
                complete = 0;
                break;
            }

            plan->slots[j].index = j;
            plan->slots[j].samples = exp;
            plan->slots[j].start = coff;
            plan->slots[j].length = pr.frame_bytes;
            coff = pr.next_off;

            if (work > limits->max_work)
                goto limit;
        }

        if (complete && coff == g->file_size) {
            ++candidates;
            winner = c;
            /* Keep this chain in slots; a later complete candidate overwrites. */
        }

        if (work > limits->max_work)
            goto limit;

        if (c == UINT64_MAX)
            break;
        ++c;
    }

    /* The uniqueness scan has finished. */
    if (candidates == 0u) {
        tr_plan_free(plan);
        return TTA_RECOVER_NO_PATH;
    }
    if (candidates >= 2u) {
        tr_plan_free(plan);
        return TTA_RECOVER_AMBIGUOUS;
    }

    plan->kind = TR_PLAN_RECOVERED;
    plan->lost_index = first_fail;
    plan->skipped_bytes = winner - b;

    /* The lost slot has no bytes to decode, but it carries its source
     * frame's nominal sample count so the output stage writes the equal
     * length silence at the correct position. */
    plan->slots[first_fail].index = first_fail;
    plan->slots[first_fail].samples = tr_expected_samples(g, first_fail);
    plan->slots[first_fail].start = 0;
    plan->slots[first_fail].length = 0;

    report->samples_written = g->samples;
    report->lost_frames = 1;
    report->lost_frame = (uint64_t)first_fail;
    report->skipped_bytes = winner - b;
    return TTA_RECOVER_OK;

limit:
    tr_plan_free(plan);
    return TTA_RECOVER_LIMIT;
io_error:
    tr_plan_free(plan);
    return TTA_RECOVER_IO;
nomem:
    tr_plan_free(plan);
    return TTA_RECOVER_NOMEM;
}

/* ------------------------------------------------------------------ */
/* Production decoder IO glue (libtta singleton decoder)              */
/* ------------------------------------------------------------------ */

struct tr_dec_io {
    TTA_io_callback cb;
    FILE *f;
};

static TTAint32 tr_dec_read(TTA_io_callback *cb, TTAuint8 *p, TTAuint32 n)
{
    struct tr_dec_io *io = (struct tr_dec_io *)cb;
    size_t got = fread(p, 1, (size_t)n, io->f);
    return (TTAint32)got;
}

static TTAint64 tr_dec_seek(TTA_io_callback *cb, TTAint64 offset)
{
    struct tr_dec_io *io = (struct tr_dec_io *)cb;
    if (fseeko(io->f, (off_t)offset, SEEK_SET) != 0)
        return (TTAint64)-1;
    return (TTAint64)ftello(io->f);
}

/* ------------------------------------------------------------------ */
/* Public entry point                                                  */
/* ------------------------------------------------------------------ */

int tta_recover(FILE *input, FILE *output,
               const struct tta_recover_limits *limits,
               struct tta_recover_report *report)
{
    struct tr_geom geom;
    struct tr_plan plan;
    struct tta_recover_report planned;
    struct tr_dec_io io;
    TTA_info info;
    uint8_t *pcm = NULL;
    size_t frame_pcm_cap;
    uint32_t i;
    int rc;
    int out_rc = TTA_RECOVER_OK;
    uint64_t written_frames = 0;

    if (input == NULL || output == NULL || limits == NULL || report == NULL)
        return TTA_RECOVER_INVALID;
    if (input == output)
        return TTA_RECOVER_INVALID;
    if (limits->scan_bytes < 1u || limits->scan_bytes > 1048576u ||
        limits->max_work == 0u)
        return TTA_RECOVER_INVALID;

    /* Header validation is part of planning; on failure *report/output stay. */
    rc = tr_read_geometry(input, &geom);
    if (rc != TTA_RECOVER_OK)
        return rc;

    rc = tr_plan_run(input, &geom, limits,
                     tr_real_probe_frame, NULL, &plan, &planned);
    if (rc != TTA_RECOVER_OK)
        return rc; /* NO_PATH / AMBIGUOUS / LIMIT / IO / NOMEM: untouched */

    /* One frame of sound only (plus a small slack for the 24 bit writer's
     * 4 byte store with 3 byte advance used by the scalar decoder). */
    frame_pcm_cap = (size_t)geom.std_samples * geom.nch * geom.depth + 16u;
    pcm = (uint8_t *)malloc(frame_pcm_cap);
    if (pcm == NULL) {
        tr_plan_free(&plan);
        return TTA_RECOVER_NOMEM;
    }

    /* Commit the planning report only once the plan is feasible to output. */
    *report = planned;
    report->samples_written = 0;

    memset(&io, 0, sizeof(io));
    io.f = input;
    io.cb.read = tr_dec_read;
    io.cb.write = NULL;
    io.cb.seek = tr_dec_seek;

    memset(&info, 0, sizeof(info));
    info.format = TTA_FORMAT_SIMPLE;
    info.nch = geom.nch;
    info.bps = geom.bps;
    info.sps = geom.rate;
    info.samples = geom.samples;

    tta_decoder_new(&io.cb);
    if (tta_decoder_init_set_info(&info) != 0) {
        tta_decoder_done();
        free(pcm);
        tr_plan_free(&plan);
        return TTA_RECOVER_FORMAT;
    }

    if (fseeko(output, 0, SEEK_SET) != 0) {
        out_rc = TTA_RECOVER_IO;
        goto output_done;
    }

    for (i = 0; i < geom.frame_count; ++i) {
        uint32_t pcm_bytes = plan.slots[i].samples * geom.nch * geom.depth;

        if (plan.kind == TR_PLAN_RECOVERED && i == plan.lost_index) {
            /* Lost source frame: equal-length silence at its original spot. */
            memset(pcm, 0, pcm_bytes);
        } else {
            if (fseeko(input, (off_t)plan.slots[i].start, SEEK_SET) != 0) {
                out_rc = TTA_RECOVER_IO;
                break;
            }
            if (tta_decoder_frame_reset(i, &io.cb) != 0) {
                out_rc = TTA_RECOVER_IO;
                break;
            }
            /*
             * Use the stream decoder with an exact one-frame output bound:
             * it stops on dec_fpos == frame length (the process_frame helper
             * additionally exits on a FIFO byte-count heuristic that can
             * fire one sample early when the final entropy byte is prefetched
             * into the bit cache).  The bound makes the call return after
             * exactly this frame; the frame CRC is still checked inside.
             */
            rc = tta_decoder_process_stream(pcm, pcm_bytes, NULL);
            if (rc < 0 || (uint32_t)rc != plan.slots[i].samples) {
                out_rc = TTA_RECOVER_IO;
                break;
            }
        }

        if (fwrite(pcm, 1, pcm_bytes, output) != pcm_bytes) {
            out_rc = TTA_RECOVER_IO; /* partial output may remain */
            break;
        }
        written_frames += plan.slots[i].samples;
        report->samples_written = written_frames;
    }

    if (out_rc == TTA_RECOVER_OK &&
        (fflush(output) != 0 || ferror(output)))
        out_rc = TTA_RECOVER_IO;

output_done:
    tta_decoder_done();
    free(pcm);
    tr_plan_free(&plan);

    if (out_rc != TTA_RECOVER_OK)
        return out_rc;

    report->samples_written = geom.samples;
    return TTA_RECOVER_OK;
}
