// decorr_common.h
//
// Shared machinery for the independent decorrelation reference tests.
//
// This header contains, entirely independent of the production decorrelation code:
//
//   * an implementation of the weight arithmetic and the weight/log metadata conversions
//     (the production apply_weight / update_weight / store_weight / restore_weight /
//     wp_log2s / wp_exp2s functions are never called);
//   * a "natural time" decorrelation model that keeps each pass's history in chronological
//     order and never rotates a ring buffer;
//   * a generator that builds legal WavPack blocks from an explicit residual plan plus an
//     explicit, ordered list of terms, weights and initial history;
//   * an in-memory WavpackStreamReader64 adapter that drives the public decoder chain
//     (WavpackOpenFileInputEx64 / WavpackUnpackSamples / WavpackSeekSample64);
//   * comparison helpers that report the first deviating block, pass, channel, sample
//     position and state field, plus per-term comparison counters.
//
// Exactly one translation unit per test executable defines DREF_HOST and thereby emits the
// read-only hook functions the library calls when it is compiled with WAVPACK_DECORR_OBSERVE.

#ifndef DECORR_COMMON_H
#define DECORR_COMMON_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "wavpack.h"
#include "wavpack_local.h"

#define DREF_MAXFRAMES      128
#define DREF_MAXTERMS       16
#define DREF_MAXHIST        (DREF_MAXFRAMES + 32)
#define DREF_MAXBLOCKS      16
#define DREF_MAXCH          2
#define DREF_LOG_ENTRIES    4096

#if defined(__GNUC__) || defined(__clang__)
#define DREF_UNUSED __attribute__((unused))
#else
#define DREF_UNUSED
#endif

//////////////////////////////////////////////////////////////////////////////
// Independent numeric primitives
//////////////////////////////////////////////////////////////////////////////

// Floor division with a strictly positive divisor; this is the exact semantic of the
// required prediction contribution floor((weight * source + 512) / 1024).
static int64_t dref_fdiv (int64_t a, int64_t b)
{
    int64_t q = a / b, r = a % b;

    if (r && ((r < 0) != (b < 0)))
        q--;

    return q;
}

static int64_t dref_predict64 (int64_t weight, int64_t source)
{
    return dref_fdiv (weight * source + 512, 1024);
}

// Ordinary (positive-term) update: direction from the sign of (prediction source XOR
// residual), magnitude delta, no clipping.
static int32_t dref_update_weight (int32_t weight, int32_t delta, int32_t source, int32_t result)
{
    if (source && result)
        weight += ((source ^ result) < 0) ? -delta : delta;

    return weight;
}

// Negative-term update: same sign rule, but clipped to +/-1024 on every update.
static int32_t dref_update_weight_clip (int32_t weight, int32_t delta, int32_t source, int32_t result)
{
    if (source && result) {
        int64_t w = ((source ^ result) < 0) ? (int64_t) weight - delta : (int64_t) weight + delta;

        if (w > 1024)
            w = 1024;
        else if (w < -1024)
            w = -1024;

        weight = (int32_t) w;
    }

    return weight;
}

//////////////////////////////////////////////////////////////////////////////
// Independent weight / log metadata conversions
//
// The log and exp tables are generated from their mathematical definitions using the system
// math library (not copied from the production tables).  They reproduce the reference
// encoder's 8-bit log representation exactly.
//////////////////////////////////////////////////////////////////////////////

static unsigned char dref_log2_table [256];
static unsigned char dref_exp2_table [256];
static int dref_tables_ready;

static int dref_nbits (uint32_t v)
{
    int n = 0;

    while (v) {
        n++;
        v >>= 1;
    }

    return n;
}

static void dref_init_tables (void)
{
    int i;

    if (dref_tables_ready)
        return;

    for (i = 0; i < 256; ++i) {
        dref_log2_table [i] = (unsigned char) floor (256.0 * log2 (1.0 + i / 256.0) + 0.5);
        dref_exp2_table [i] = (unsigned char) floor (256.0 * (pow (2.0, i / 256.0) - 1.0) + 0.5);
    }

    dref_tables_ready = 1;
}

static int dref_wp_log2 (uint32_t avalue)
{
    int dbits;

    if ((avalue += avalue >> 9) < (1U << 8)) {
        dbits = dref_nbits (avalue);
        return (dbits << 8) + dref_log2_table [(avalue << (9 - dbits)) & 0xff];
    }
    else {
        if (avalue < (1UL << 16))
            dbits = dref_nbits (avalue >> 8) + 8;
        else if (avalue < (1UL << 24))
            dbits = dref_nbits (avalue >> 16) + 16;
        else
            dbits = dref_nbits (avalue >> 24) + 24;

        return (dbits << 8) + dref_log2_table [(avalue >> (dbits - 9)) & 0xff];
    }
}

static int dref_wp_log2s (int32_t value)
{
    return (value < 0) ? -dref_wp_log2 (-value) : dref_wp_log2 (value);
}

static int32_t dref_wp_exp2s (int log)
{
    uint32_t value;

    if (log < 0)
        return ~((uint32_t) dref_wp_exp2s (-log) - 1);

    value = dref_exp2_table [log & 0xff] | 0x100;

    if ((log >>= 8) <= 9)
        return (int32_t) (value >> (9 - log));
    else
        return (int32_t) (value << ((log - 9) & 0x1f));
}

static signed char dref_store_weight (int weight)
{
    if (weight > 1024)
        weight = 1024;
    else if (weight < -1024)
        weight = -1024;

    if (weight > 0)
        weight -= (weight + 64) >> 7;

    return (signed char) ((weight + 4) >> 3);
}

static int dref_restore_weight (signed char weight)
{
    int result = (int) weight * 8;

    if (result > 0)
        result += (result + 64) >> 7;

    return result;
}

//////////////////////////////////////////////////////////////////////////////
// Test plans and generated blocks
//////////////////////////////////////////////////////////////////////////////

// One declared term.  The array index is the declaration order written into the metadata;
// the decoder executes the declared terms in reverse order.
struct dref_plan_term {
    int term, delta;
    int weight_A, weight_B;              // requested weights (metadata rounds them)
    int32_t samples_A [MAX_TERM], samples_B [MAX_TERM];  // positive/special initial history
    int32_t prev_A, prev_B;              // negative-term saved previous opposite values
};

typedef struct {
    int nch;                             // 1 or 2
    int bits;                            // 16 or 24
    int frames;
    int64_t block_index;
    int srate_index;                     // index into the standard sample-rate table
    int nterms;
    struct dref_plan_term terms [DREF_MAXTERMS];
    int weight_count;                    // declared terms whose weights are stored
    int sample_count;                    // declared terms whose history is stored
    int64_t total_samples;               // value written to every block header (0 => this block)
    int32_t residuals [DREF_MAXFRAMES * DREF_MAXCH];
} dref_plan;

typedef struct {
    unsigned char *bytes;
    int length;
    int64_t block_index;
    int frames;
    int nch;
    int bits;
    int32_t residuals [DREF_MAXFRAMES * DREF_MAXCH];
} dref_block;

typedef struct {
    dref_block blocks [DREF_MAXBLOCKS];
    int num_blocks;
    unsigned char *wire;
    int wire_length;
    int64_t total_samples;
} dref_file;

//////////////////////////////////////////////////////////////////////////////
// Failure reporting and counters
//////////////////////////////////////////////////////////////////////////////

static int dref_failures;
static int dref_checks;
static int64_t dref_term_frames [24];   // slot = term + 3 for -3..18
static int64_t dref_chain_frames;

static int dref_term_slot (int term)
{
    return term + 3;
}

static void dref_report_failure (int64_t block, int pass, int channel, int64_t sample,
    const char *field, long got, long want)
{
    dref_failures++;

    if (dref_failures <= 40)
        printf ("DECORR_MISMATCH block=%lld pass=%d channel=%d sample=%lld field=%s got=%ld want=%ld\n",
            (long long) block, pass, channel, (long long) sample, field, got, want);
}

static void dref_note_term (int term, int frames)
{
    int slot = dref_term_slot (term);

    if (slot >= 0 && slot < (int) (sizeof (dref_term_frames) / sizeof (dref_term_frames [0])) && frames > 0)
        dref_term_frames [slot] += frames;
}

//////////////////////////////////////////////////////////////////////////////
// Natural-time model
//////////////////////////////////////////////////////////////////////////////

struct dref_pass {
    int term, delta;
    int32_t weight_A, weight_B;
    int32_t hist_A [DREF_MAXHIST], hist_B [DREF_MAXHIST];  // oldest at 0, newest last
    int hist_len;
    int32_t prev_A, prev_B;              // negative-term saved previous opposite values
};

typedef struct {
    int valid;
    int64_t block_index;
    int frames;
    int nch;
    int64_t pos;
    int nterms;
    struct dref_pass pass [DREF_MAXTERMS];   // declaration order
    const dref_block *source;
    // Full-model PCM for the current block, decoded once in block order.  Used to validate
    // reads that begin at an arbitrary seek target.
    int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];
    int pcm_ready;
} dref_model;

//////////////////////////////////////////////////////////////////////////////
// Metadata emission (independent of copy_metadata)
//////////////////////////////////////////////////////////////////////////////

static int dref_add_metadata (unsigned char *block, int *ckSize, int capacity,
    unsigned char id, const void *data, int length)
{
    int mdsize = length + (length & 1);
    unsigned char *p = block + 8 + *ckSize;

    mdsize += (length > 510) ? 4 : 2;

    if (8 + *ckSize + mdsize > capacity)
        return 0;

    p [0] = (unsigned char) (id | (length & 1 ? ID_ODD_SIZE : 0));
    p [1] = (unsigned char) ((length + 1) >> 1);

    if (length > 510) {
        p [0] |= ID_LARGE;
        p [2] = (unsigned char) ((length + 1) >> 9);
        p [3] = (unsigned char) ((length + 1) >> 17);
    }

    if (data && length) {
        memcpy (p + (length > 510 ? 4 : 2), data, length);

        if (length & 1)
            p [mdsize - 1] = 0;
    }

    *ckSize += mdsize;
    return 1;
}

//////////////////////////////////////////////////////////////////////////////
// Residual bitstream emission (reuses only the library entropy writer)
//////////////////////////////////////////////////////////////////////////////

static void dref_bs_write (Bitstream *bs)
{
    bs->ptr = bs->buf;
    bs->error = 1;
}

static int dref_encode_residuals (const int32_t *interleaved, int count, uint32_t header_flags,
    unsigned char *out, int out_capacity)
{
    WavpackStream ws;
    int bytes;

    memset (&ws, 0, sizeof (ws));
    ws.wphdr.flags = header_flags;
    init_words (&ws);

    memset (out, 0, (size_t) out_capacity);
    ws.wvbits.buf = ws.wvbits.ptr = (uint16_t *) out;
    ws.wvbits.end = (uint16_t *) (out + out_capacity);
    ws.wvbits.wrap = dref_bs_write;
    ws.wvbits.error = ws.wvbits.sr = ws.wvbits.bc = 0;

    send_words_lossless (&ws, (int32_t *) interleaved, count);
    flush_word (&ws);

    while (ws.wvbits.bc)
        putbit_1 (&ws.wvbits);

    if (ws.wvbits.error)
        return -1;

    bytes = (int) (ws.wvbits.ptr - ws.wvbits.buf) * (int) sizeof (*(ws.wvbits.buf));
    return bytes;
}

//////////////////////////////////////////////////////////////////////////////
// Block builder
//////////////////////////////////////////////////////////////////////////////

static uint32_t dref_header_flags (int nch, int bits, int srate_index)
{
    uint32_t bytes = (uint32_t) ((bits + 7) / 8);
    uint32_t flags = bytes - 1;

    if (nch == 1)
        flags |= MONO_FLAG;

    flags |= ((bytes * 8 - 1) << MAG_LSB) & MAG_MASK;
    flags |= ((uint32_t) srate_index << SRATE_LSB) & SRATE_MASK;
    flags |= INITIAL_BLOCK | FINAL_BLOCK;

    if (bits < (int) (bytes * 8))
        flags |= ((bytes * 8 - (uint32_t) bits) << SHIFT_LSB) & SHIFT_MASK;

    return flags;
}

static uint32_t dref_audio_crc (const int32_t *pcm, int frames, int nch)
{
    uint32_t crc = 0xffffffff;
    int i;

    if (nch == 1)
        for (i = 0; i < frames; ++i)
            crc += (crc << 1) + (uint32_t) pcm [i];
    else
        for (i = 0; i < frames; ++i)
            crc += (crc << 3) + ((uint32_t) pcm [i * 2] << 1) + pcm [i * 2] + pcm [i * 2 + 1];

    return crc;
}

static unsigned char *dref_build_block (const dref_plan *plan, const int32_t *model_pcm,
    int *out_length)
{
    unsigned char block [256 * 1024];
    unsigned char scratch [256 * 1024];
    unsigned char terms_meta [DREF_MAXTERMS];
    unsigned char weights_meta [DREF_MAXTERMS * 2];
    unsigned char samples_meta [DREF_MAXTERMS * 8 * 2];
    unsigned char entropy_meta [12];
    unsigned char *final;
    WavpackHeader *h = (WavpackHeader *) block;
    int i, j, k, ckSize = 24, wlen = 0, slen = 0, bitlen;
    const int capacity = (int) sizeof (block);
    int32_t interleaved [DREF_MAXFRAMES * DREF_MAXCH];
    uint32_t flags = dref_header_flags (plan->nch, plan->bits, plan->srate_index);
    uint32_t crc = dref_audio_crc (model_pcm, plan->frames, plan->nch);

    memset (block, 0, sizeof (block));
    memcpy (h->ckID, "wvpk", 4);
    h->ckSize = 24;
    h->version = MAX_STREAM_VERS;
    SET_TOTAL_SAMPLES (*h, plan->total_samples ? plan->total_samples : plan->block_index + plan->frames);
    SET_BLOCK_INDEX (*h, plan->block_index);
    h->block_samples = (uint32_t) plan->frames;
    h->flags = flags;
    h->crc = crc;

    for (i = 0; i < plan->nterms; ++i)
        terms_meta [i] = (unsigned char) (((plan->terms [i].term + 5) & 0x1f) |
            ((plan->terms [i].delta << 5) & 0xe0));

    // A mono block cannot declare negative terms (the decoder rejects them); they are a
    // stereo-only construct.  The model treats them as zero-strength absences.
    if (plan->nch == 1)
        for (i = 0; i < plan->nterms; ++i)
            if (plan->terms [i].term < 0)
                terms_meta [i] = (unsigned char) ((0 + 5) & 0x1f);

    if (!dref_add_metadata (block, &ckSize, capacity, ID_DECORR_TERMS, terms_meta, plan->nterms))
        return NULL;

    for (i = 0; i < plan->weight_count && i < plan->nterms; ++i) {
        weights_meta [wlen++] = (unsigned char) dref_store_weight (plan->terms [i].weight_A);

        if (plan->nch == 2)
            weights_meta [wlen++] = (unsigned char) dref_store_weight (plan->terms [i].weight_B);
    }

    if (!dref_add_metadata (block, &ckSize, capacity, ID_DECORR_WEIGHTS, weights_meta, wlen))
        return NULL;

    for (i = 0; i < plan->sample_count && i < plan->nterms; ++i) {
        const struct dref_plan_term *t = &plan->terms [i];

        if (t->term > MAX_TERM) {
            int temp = dref_wp_log2s (t->samples_A [0]);
            samples_meta [slen++] = (unsigned char) temp;
            samples_meta [slen++] = (unsigned char) (temp >> 8);
            temp = dref_wp_log2s (t->samples_A [1]);
            samples_meta [slen++] = (unsigned char) temp;
            samples_meta [slen++] = (unsigned char) (temp >> 8);

            if (plan->nch == 2) {
                temp = dref_wp_log2s (t->samples_B [0]);
                samples_meta [slen++] = (unsigned char) temp;
                samples_meta [slen++] = (unsigned char) (temp >> 8);
                temp = dref_wp_log2s (t->samples_B [1]);
                samples_meta [slen++] = (unsigned char) temp;
                samples_meta [slen++] = (unsigned char) (temp >> 8);
            }
        }
        else if (t->term < 0) {
            int temp = dref_wp_log2s (t->prev_A);
            samples_meta [slen++] = (unsigned char) temp;
            samples_meta [slen++] = (unsigned char) (temp >> 8);
            temp = dref_wp_log2s (t->prev_B);
            samples_meta [slen++] = (unsigned char) temp;
            samples_meta [slen++] = (unsigned char) (temp >> 8);
        }
        else {
            for (k = 0; k < t->term; ++k) {
                int temp = dref_wp_log2s (t->samples_A [k]);
                samples_meta [slen++] = (unsigned char) temp;
                samples_meta [slen++] = (unsigned char) (temp >> 8);

                if (plan->nch == 2) {
                    temp = dref_wp_log2s (t->samples_B [k]);
                    samples_meta [slen++] = (unsigned char) temp;
                    samples_meta [slen++] = (unsigned char) (temp >> 8);
                }
            }
        }
    }

    if (!dref_add_metadata (block, &ckSize, capacity, ID_DECORR_SAMPLES, samples_meta, slen))
        return NULL;

    memset (entropy_meta, 0, sizeof (entropy_meta));
    if (!dref_add_metadata (block, &ckSize, capacity, ID_ENTROPY_VARS, entropy_meta,
            plan->nch == 1 ? 6 : 12))
        return NULL;

    for (i = 0; i < plan->frames; ++i)
        for (j = 0; j < plan->nch; ++j)
            interleaved [i * plan->nch + j] = plan->residuals [i * plan->nch + j];

    bitlen = dref_encode_residuals (interleaved, plan->frames, flags,
        scratch, (int) sizeof (scratch));

    if (bitlen <= 0)
        return NULL;

    if (!dref_add_metadata (block, &ckSize, capacity, ID_WV_BITSTREAM, scratch, bitlen))
        return NULL;

    h = (WavpackHeader *) block;
    h->ckSize = (uint32_t) ckSize;
    WavpackNativeToLittleEndian (h, WavpackHeaderFormat);

    final = (unsigned char *) malloc ((size_t) ckSize + 8);

    if (!final)
        return NULL;

    memcpy (final, block, (size_t) ckSize + 8);
    *out_length = ckSize + 8;
    return final;
}

//////////////////////////////////////////////////////////////////////////////
// Independent metadata reader (initialises the model)
//////////////////////////////////////////////////////////////////////////////

static void dref_model_load (dref_model *m, const dref_block *blk)
{
    const unsigned char *p = blk->bytes + sizeof (WavpackHeader);
    const unsigned char *end = blk->bytes + blk->length;
    int i;
    unsigned char *terms_bytes = NULL, *weights_bytes = NULL, *samples_bytes = NULL;
    int terms_len = 0, weights_len = 0, samples_len = 0, term_count = 0;

    memset (m, 0, sizeof (*m));
    m->block_index = blk->block_index;
    m->frames = blk->frames;
    m->nch = blk->nch;
    m->pos = 0;
    m->source = blk;

    while (p + 2 <= end) {
        unsigned char id = *p++;
        int len = *p++ << 1;
        int odd = 0;

        if (id & ID_LARGE) {
            if (p + 2 > end)
                break;
            len += *p++ << 9;
            len += *p++ << 17;
        }

        if (id & ID_ODD_SIZE) {
            odd = 1;
            id &= (unsigned char) ~ID_ODD_SIZE;
        }

        if (p + len > end)
            break;

        switch (id & ID_UNIQUE) {
            case ID_DECORR_TERMS:
                terms_bytes = (unsigned char *) p;
                terms_len = len - odd;
                break;
            case ID_DECORR_WEIGHTS:
                weights_bytes = (unsigned char *) p;
                weights_len = len - odd;
                break;
            case ID_DECORR_SAMPLES:
                samples_bytes = (unsigned char *) p;
                samples_len = len - odd;
                break;
            default:
                break;
        }

        p += len;
    }

    if (terms_bytes)
        for (i = 0; i < terms_len && i < DREF_MAXTERMS; ++i) {
            m->pass [i].term = (int) (terms_bytes [i] & 0x1f) - 5;
            m->pass [i].delta = (terms_bytes [i] >> 5) & 0x7;

            if (m->pass [i].term != 0)
                term_count++;
        }

    m->nterms = term_count;

    if (weights_bytes) {
        int count = weights_len / (m->nch == 1 ? 1 : 2);

        for (i = 0; i < count && i < term_count; ++i) {
            m->pass [i].weight_A = dref_restore_weight ((signed char) weights_bytes [i * m->nch]);

            if (m->nch == 2)
                m->pass [i].weight_B = dref_restore_weight ((signed char) weights_bytes [i * 2 + 1]);
        }
    }

    if (samples_bytes) {
        const unsigned char *sp = samples_bytes;
        const unsigned char *se = samples_bytes + samples_len;

        for (i = 0; i < term_count && sp < se; ++i) {
            struct dref_pass *ps = &m->pass [i];

            if (ps->term > MAX_TERM) {
                int32_t a0, a1, b0 = 0, b1 = 0;

                if (sp + (m->nch == 1 ? 4 : 8) > se)
                    break;

                a0 = dref_wp_exp2s ((int16_t) (sp [0] + (sp [1] << 8)));
                a1 = dref_wp_exp2s ((int16_t) (sp [2] + (sp [3] << 8)));
                sp += 4;

                if (m->nch == 2) {
                    b0 = dref_wp_exp2s ((int16_t) (sp [0] + (sp [1] << 8)));
                    b1 = dref_wp_exp2s ((int16_t) (sp [2] + (sp [3] << 8)));
                    sp += 4;
                }

                ps->hist_A [0] = a1;
                ps->hist_A [1] = a0;
                ps->hist_B [0] = b1;
                ps->hist_B [1] = b0;
                ps->hist_len = 2;
            }
            else if (ps->term < 0) {
                if (sp + 4 > se)
                    break;

                ps->prev_A = dref_wp_exp2s ((int16_t) (sp [0] + (sp [1] << 8)));
                ps->prev_B = dref_wp_exp2s ((int16_t) (sp [2] + (sp [3] << 8)));
                sp += 4;
            }
            else {
                int k;

                for (k = 0; k < ps->term; ++k) {
                    if (sp + (m->nch == 1 ? 2 : 4) > se)
                        break;

                    ps->hist_A [k] = dref_wp_exp2s ((int16_t) (sp [0] + (sp [1] << 8)));
                    sp += 2;

                    if (m->nch == 2) {
                        ps->hist_B [k] = dref_wp_exp2s ((int16_t) (sp [0] + (sp [1] << 8)));
                        sp += 2;
                    }
                }

                if (k == ps->term)
                    ps->hist_len = ps->term;
                else
                    break;
            }
        }
    }

    // Positive and extrapolating terms without stored history start from zero samples.
    for (i = 0; i < term_count; ++i) {
        struct dref_pass *ps = &m->pass [i];

        if (ps->term > MAX_TERM && ps->hist_len == 0)
            ps->hist_len = 2;
        else if (ps->term > 0 && ps->term <= MAX_TERM && ps->hist_len == 0)
            ps->hist_len = ps->term;
    }

    m->valid = 1;
}

//////////////////////////////////////////////////////////////////////////////
// Checked arithmetic
//////////////////////////////////////////////////////////////////////////////

static int dref_check_i32 (int64_t value, int64_t block, int pass, int channel,
    int64_t sample, const char *field)
{
    if (value > INT32_MAX || value < INT32_MIN) {
        dref_report_failure (block, pass, channel, sample, field, (long) value, 0);
        return 0;
    }

    dref_checks++;
    return 1;
}

//////////////////////////////////////////////////////////////////////////////
// Model execution
//////////////////////////////////////////////////////////////////////////////

static void dref_apply_positive (dref_model *m, int pass_index, int32_t *buf, int count, int count_frames)
{
    struct dref_pass *ps = &m->pass [pass_index];
    int nch = m->nch, term = ps->term;
    int64_t block = m->block_index, base = m->pos;
    int i;

    dref_note_term (term, count_frames);

    for (i = 0; i < count; ++i) {
        int c;

        for (c = 0; c < nch; ++c) {
            int32_t in = buf [i * nch + c], out, w;
            int32_t *hist = (c == 0) ? ps->hist_A : ps->hist_B;
            int64_t src, pred;

            if (term <= MAX_TERM)
                src = hist [ps->hist_len - term];
            else if (term == 17)
                src = 2 * (int64_t) hist [ps->hist_len - 1] - hist [ps->hist_len - 2];
            else
                src = hist [ps->hist_len - 1] +
                    dref_fdiv ((int64_t) hist [ps->hist_len - 1] - hist [ps->hist_len - 2], 2);

            if (!dref_check_i32 (src, block, pass_index, c, base + i, "source"))
                return;

            if (!dref_check_i32 ((int64_t) (c == 0 ? ps->weight_A : ps->weight_B) * (int32_t) src,
                    block, pass_index, c, base + i, "weight*source"))
                return;

            if (!dref_check_i32 ((int64_t) (c == 0 ? ps->weight_A : ps->weight_B) * (int32_t) src + 512,
                    block, pass_index, c, base + i, "weight*source+512"))
                return;

            pred = dref_predict64 ((c == 0) ? ps->weight_A : ps->weight_B, (int32_t) src);

            if (!dref_check_i32 (pred, block, pass_index, c, base + i, "prediction"))
                return;

            if (!dref_check_i32 ((int64_t) in + pred, block, pass_index, c, base + i, "output"))
                return;

            out = (int32_t) ((int64_t) in + pred);
            buf [i * nch + c] = out;

            w = dref_update_weight ((c == 0) ? ps->weight_A : ps->weight_B, ps->delta, (int32_t) src, in);

            if (!dref_check_i32 (w, block, pass_index, c, base + i, "weight"))
                return;

            if (c == 0)
                ps->weight_A = w;
            else
                ps->weight_B = w;

            hist [ps->hist_len] = out;
        }

        ps->hist_len++;
    }
}

static void dref_apply_negative (dref_model *m, int pass_index, int32_t *buf, int count, int count_frames)
{
    struct dref_pass *ps = &m->pass [pass_index];
    int term = ps->term;
    int64_t block = m->block_index, base = m->pos;
    int i;

    dref_note_term (term, count_frames);

    for (i = 0; i < count; ++i) {
        int32_t resL = buf [i * 2], resR = buf [i * 2 + 1];
        int32_t srcA, srcB, outL, outR;
        int64_t predL, predR;

        if (term == -1) {
            srcA = ps->prev_A;
            predL = dref_predict64 (ps->weight_A, srcA);
            if (!dref_check_i32 ((int64_t) resL + predL, block, pass_index, 0, base + i, "output"))
                return;
            outL = (int32_t) ((int64_t) resL + predL);
            ps->weight_A = dref_update_weight_clip (ps->weight_A, ps->delta, srcA, resL);

            srcB = outL;
            predR = dref_predict64 (ps->weight_B, srcB);
            if (!dref_check_i32 ((int64_t) resR + predR, block, pass_index, 1, base + i, "output"))
                return;
            outR = (int32_t) ((int64_t) resR + predR);
            ps->weight_B = dref_update_weight_clip (ps->weight_B, ps->delta, srcB, resR);

            buf [i * 2] = outL;
            buf [i * 2 + 1] = outR;
            ps->prev_A = outR;
        }
        else if (term == -2) {
            srcB = ps->prev_B;
            predR = dref_predict64 (ps->weight_B, srcB);
            if (!dref_check_i32 ((int64_t) resR + predR, block, pass_index, 1, base + i, "output"))
                return;
            outR = (int32_t) ((int64_t) resR + predR);
            ps->weight_B = dref_update_weight_clip (ps->weight_B, ps->delta, srcB, resR);

            srcA = outR;
            predL = dref_predict64 (ps->weight_A, srcA);
            if (!dref_check_i32 ((int64_t) resL + predL, block, pass_index, 0, base + i, "output"))
                return;
            outL = (int32_t) ((int64_t) resL + predL);
            ps->weight_A = dref_update_weight_clip (ps->weight_A, ps->delta, srcA, resL);

            buf [i * 2] = outL;
            buf [i * 2 + 1] = outR;
            ps->prev_B = outL;
        }
        else { // -3: each channel uses its own saved previous opposite value
            srcA = ps->prev_A;
            srcB = ps->prev_B;

            predL = dref_predict64 (ps->weight_A, srcA);
            if (!dref_check_i32 ((int64_t) resL + predL, block, pass_index, 0, base + i, "output"))
                return;
            outL = (int32_t) ((int64_t) resL + predL);
            ps->weight_A = dref_update_weight_clip (ps->weight_A, ps->delta, srcA, resL);

            predR = dref_predict64 (ps->weight_B, srcB);
            if (!dref_check_i32 ((int64_t) resR + predR, block, pass_index, 1, base + i, "output"))
                return;
            outR = (int32_t) ((int64_t) resR + predR);
            ps->weight_B = dref_update_weight_clip (ps->weight_B, ps->delta, srcB, resR);

            buf [i * 2] = outL;
            buf [i * 2 + 1] = outR;
            ps->prev_A = outR;
            ps->prev_B = outL;
        }
    }
}

static void dref_apply_pass (dref_model *m, int pass_index, int32_t *buf, int count, int count_frames)
{
    if (m->pass [pass_index].term == 0)
        return;
    else if (m->pass [pass_index].term < 0)
        dref_apply_negative (m, pass_index, buf, count, count_frames);
    else
        dref_apply_positive (m, pass_index, buf, count, count_frames);
}

// Decode [start, start+count) of the current block: copy the residual plan slice, then run the
// declared terms in reverse declaration order (the decoder's execution order).  When
// count_frames is 0 the chunk is only used to advance state (a seek/skip) and is not counted.
static void dref_decode_chunk (dref_model *m, int start, int count, int32_t *out, int count_frames)
{
    int i, j, p;

    for (i = 0; i < count; ++i)
        for (j = 0; j < m->nch; ++j)
            out [i * m->nch + j] = m->source->residuals [(start + i) * m->nch + j];

    for (p = m->nterms - 1; p >= 0; --p)
        dref_apply_pass (m, p, out, count, count_frames);

    m->pos = start + count;
}

//////////////////////////////////////////////////////////////////////////////
// Observation log
//////////////////////////////////////////////////////////////////////////////

struct dref_obs_entry {
    int instance;
    int stream;
    int64_t block_index;
    int64_t sample_index;
    uint32_t flags;
    int count;
    int32_t residuals [DREF_MAXFRAMES * DREF_MAXCH];
    int num_terms;
    struct decorr_pass passes [MAX_NTERMS];
};

static struct dref_obs_entry dref_obs [DREF_LOG_ENTRIES];
static int dref_obs_count;
static int dref_active_instance;

#ifdef DREF_HOST

void wavpack_decorr_observe_residuals (int stream_index, int64_t block_index, int64_t sample_index,
    uint32_t flags, const int32_t *buffer, uint32_t count)
{
    struct dref_obs_entry *e;
    int nch = (flags & MONO_DATA) ? 1 : 2;
    uint32_t i;

    if (dref_obs_count >= DREF_LOG_ENTRIES || count > DREF_MAXFRAMES)
        return;

    e = &dref_obs [dref_obs_count++];
    memset (e, 0, sizeof (*e));
    e->instance = dref_active_instance;
    e->stream = stream_index;
    e->block_index = block_index;
    e->sample_index = sample_index;
    e->flags = flags;
    e->count = (int) count;

    for (i = 0; i < count * (uint32_t) nch && i < DREF_MAXFRAMES * DREF_MAXCH; ++i)
        e->residuals [i] = buffer [i];
}

void wavpack_decorr_observe_passes (int stream_index, int64_t block_index, int64_t sample_index,
    uint32_t flags, const struct decorr_pass *passes, int num_terms, uint32_t count)
{
    struct dref_obs_entry *e;

    (void) flags;

    if (!dref_obs_count)
        return;

    e = &dref_obs [dref_obs_count - 1];

    if (e->instance == dref_active_instance && e->block_index == block_index &&
        e->sample_index == sample_index && e->count == (int) count && e->stream == stream_index &&
        e->num_terms == 0) {
            e->num_terms = num_terms;
            memcpy (e->passes, passes, sizeof (struct decorr_pass) * (size_t) num_terms);
    }
}

#endif // DREF_HOST

//////////////////////////////////////////////////////////////////////////////
// Memory-backed WavpackStreamReader64
//////////////////////////////////////////////////////////////////////////////

typedef struct {
    const unsigned char *data;
    int64_t length, pos;
} dref_mem;

static int32_t dref_mem_read (void *id, void *data, int32_t bcount)
{
    dref_mem *m = (dref_mem *) id;

    if (m->pos >= m->length)
        return 0;

    if (m->pos + bcount > m->length)
        bcount = (int32_t) (m->length - m->pos);

    memcpy (data, m->data + m->pos, (size_t) bcount);
    m->pos += bcount;
    return bcount;
}

static int64_t dref_mem_get_pos (void *id)
{
    return ((dref_mem *) id)->pos;
}

static int dref_mem_set_pos_abs (void *id, int64_t pos)
{
    dref_mem *m = (dref_mem *) id;

    if (pos < 0 || pos > m->length)
        return -1;

    m->pos = pos;
    return 0;
}

static int dref_mem_set_pos_rel (void *id, int64_t delta, int mode)
{
    dref_mem *m = (dref_mem *) id;
    int64_t base = (mode == SEEK_SET) ? 0 : (mode == SEEK_CUR) ? m->pos : m->length;

    return dref_mem_set_pos_abs (id, base + delta);
}

static int dref_mem_push_back (void *id, int c)
{
    dref_mem *m = (dref_mem *) id;

    if (m->pos > 0)
        m->pos--;

    return c;
}

static int64_t dref_mem_get_length (void *id)
{
    return ((dref_mem *) id)->length;
}

static int dref_mem_can_seek (void *id)
{
    (void) id;
    return 1;
}

static void dref_reader_init (WavpackStreamReader64 *r)
{
    memset (r, 0, sizeof (*r));
    r->read_bytes = dref_mem_read;
    r->get_pos = dref_mem_get_pos;
    r->set_pos_abs = dref_mem_set_pos_abs;
    r->set_pos_rel = dref_mem_set_pos_rel;
    r->push_back_byte = dref_mem_push_back;
    r->get_length = dref_mem_get_length;
    r->can_seek = dref_mem_can_seek;
}

//////////////////////////////////////////////////////////////////////////////
// File construction and comparison
//////////////////////////////////////////////////////////////////////////////

static void dref_file_reset (dref_file *f)
{
    int i;

    for (i = 0; i < f->num_blocks; ++i)
        free (f->blocks [i].bytes);

    free (f->wire);
    memset (f, 0, sizeof (*f));
}

static int dref_file_add_block (dref_file *f, const dref_plan *plan, const int32_t *model_pcm)
{
    dref_block *b;

    if (f->num_blocks >= DREF_MAXBLOCKS)
        return 0;

    b = &f->blocks [f->num_blocks];
    memset (b, 0, sizeof (*b));
    b->bytes = dref_build_block (plan, model_pcm, &b->length);

    if (!b->bytes)
        return 0;

    b->block_index = plan->block_index;
    b->frames = plan->frames;
    b->nch = plan->nch;
    b->bits = plan->bits;
    memcpy (b->residuals, plan->residuals, sizeof (int32_t) * plan->frames * plan->nch);
    f->num_blocks++;
    f->total_samples = plan->block_index + plan->frames;
    return 1;
}

static int dref_file_finish (dref_file *f)
{
    int i, total = 0, pos = 0;

    for (i = 0; i < f->num_blocks; ++i)
        total += f->blocks [i].length;

    f->wire = (unsigned char *) malloc ((size_t) total);
    f->wire_length = total;

    if (!f->wire)
        return 0;

    for (i = 0; i < f->num_blocks; ++i) {
        memcpy (f->wire + pos, f->blocks [i].bytes, (size_t) f->blocks [i].length);
        pos += f->blocks [i].length;
    }

    return 1;
}

static const dref_block *dref_find_block (const dref_file *f, int64_t block_index)
{
    int i;

    for (i = 0; i < f->num_blocks; ++i)
        if (f->blocks [i].block_index == block_index)
            return &f->blocks [i];

    return NULL;
}

// Decode the whole current block from its metadata with a fresh model to obtain reference PCM
// for every frame (used for seek re-reads that may start mid-block).
static void dref_prepare_full_pcm (dref_model *m)
{
    dref_model fresh;

    if (m->pcm_ready || !m->source)
        return;

    dref_model_load (&fresh, m->source);
    dref_decode_chunk (&fresh, 0, m->frames, m->pcm, 0);
    m->pcm_ready = 1;
}

static void dref_compare_pass_state (dref_model *m, const struct dref_obs_entry *e)
{
    int i;

    for (i = 0; i < e->num_terms && i < m->nterms; ++i) {
        const struct decorr_pass *obs = &e->passes [i];
        int declared = m->nterms - 1 - i;
        struct dref_pass *ps = &m->pass [declared];
        int64_t sample = e->sample_index + e->count;
        int term = ps->term;

        if (obs->term != term) {
            dref_report_failure (m->block_index, declared, 0, sample, "term", obs->term, term);
            continue;
        }

        if (obs->delta != ps->delta)
            dref_report_failure (m->block_index, declared, 0, sample, "delta", obs->delta, ps->delta);

        if (obs->weight_A != ps->weight_A)
            dref_report_failure (m->block_index, declared, 0, sample, "weight_A", obs->weight_A, ps->weight_A);

        if (m->nch == 2 && obs->weight_B != ps->weight_B)
            dref_report_failure (m->block_index, declared, 1, sample, "weight_B", obs->weight_B, ps->weight_B);

        if (term > 0 && term <= MAX_TERM) {
            int k;

            for (k = 0; k < term; ++k) {
                int32_t wantA = ps->hist_A [ps->hist_len - term + k];
                int32_t wantB = (m->nch == 2) ? ps->hist_B [ps->hist_len - term + k] : 0;
                char field [32];

                if (obs->samples_A [k] != wantA) {
                    snprintf (field, sizeof (field), "samples_A[%d]", k);
                    dref_report_failure (m->block_index, declared, 0, sample, field, obs->samples_A [k], wantA);
                }

                if (m->nch == 2 && obs->samples_B [k] != wantB) {
                    snprintf (field, sizeof (field), "samples_B[%d]", k);
                    dref_report_failure (m->block_index, declared, 1, sample, field, obs->samples_B [k], wantB);
                }
            }
        }
        else if (term > MAX_TERM) {
            int32_t wantA0 = ps->hist_A [ps->hist_len - 1], wantA1 = ps->hist_A [ps->hist_len - 2];
            int32_t wantB0 = (m->nch == 2) ? ps->hist_B [ps->hist_len - 1] : 0;
            int32_t wantB1 = (m->nch == 2) ? ps->hist_B [ps->hist_len - 2] : 0;

            if (obs->samples_A [0] != wantA0)
                dref_report_failure (m->block_index, declared, 0, sample, "samples_A[0]", obs->samples_A [0], wantA0);
            if (obs->samples_A [1] != wantA1)
                dref_report_failure (m->block_index, declared, 0, sample, "samples_A[1]", obs->samples_A [1], wantA1);
            if (m->nch == 2 && obs->samples_B [0] != wantB0)
                dref_report_failure (m->block_index, declared, 1, sample, "samples_B[0]", obs->samples_B [0], wantB0);
            if (m->nch == 2 && obs->samples_B [1] != wantB1)
                dref_report_failure (m->block_index, declared, 1, sample, "samples_B[1]", obs->samples_B [1], wantB1);
        }
        else {
            if (obs->samples_A [0] != ps->prev_A)
                dref_report_failure (m->block_index, declared, 0, sample, "samples_A[0]", obs->samples_A [0], ps->prev_A);
            if (m->nch == 2 && obs->samples_B [0] != ps->prev_B)
                dref_report_failure (m->block_index, declared, 1, sample, "samples_B[0]", obs->samples_B [0], ps->prev_B);
        }
    }
}

static void dref_process_entry (dref_model *m, const dref_file *f, const struct dref_obs_entry *e,
    const int32_t *call_out, uint32_t call_frames, int64_t call_start, int is_chain)
{
    const dref_block *blk = dref_find_block (f, e->block_index);
    int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];
    int i, j;

    int64_t local = e->sample_index - e->block_index;

    if (!blk) {
        dref_report_failure (e->block_index, -1, -1, e->sample_index, "block", 0, 0);
        return;
    }

    if (!m->valid || m->block_index != e->block_index) {
        dref_model_load (m, blk);
        m->pos = 0;
    }

    if (local < m->pos) {
        // A backward jump (e.g. a public seek) restarts the block; the forward history is not
        // in the metadata, so reload and re-derive full reference PCM for this block.
        dref_model_load (m, blk);
        m->pos = 0;
        dref_prepare_full_pcm (m);
    }

    while (m->pos < local) {
        int skip = (int) (local - m->pos);

        if (skip > DREF_MAXFRAMES)
            skip = DREF_MAXFRAMES;

        dref_decode_chunk (m, (int) m->pos, skip, pcm, 0);
    }

    if (local != m->pos) {
        dref_report_failure (e->block_index, -1, -1, e->sample_index, "chunk-start",
            (long) m->pos, (long) local);
        return;
    }

    if (e->count > DREF_MAXFRAMES || e->count > blk->frames - (int) local) {
        dref_report_failure (e->block_index, -1, -1, e->sample_index, "chunk-count", e->count, blk->frames);
        return;
    }

    for (i = 0; i < e->count; ++i)
        for (j = 0; j < m->nch; ++j) {
            int32_t want = blk->residuals [((int) local + i) * m->nch + j];
            int32_t got = e->residuals [i * m->nch + j];

            if (got != want) {
                dref_report_failure (e->block_index, j, j, e->sample_index + i, "residual", got, want);
                return;
            }
        }

    dref_decode_chunk (m, (int) local, e->count, pcm, e->count);

    if (is_chain)
        dref_chain_frames += e->count;

    {
        int64_t offset = e->sample_index - call_start;
        int avail = (offset >= 0 && offset < (int64_t) call_frames) ? (int) (call_frames - offset) : 0;

        if (avail > e->count)
            avail = e->count;

        for (i = 0; i < avail; ++i)
            for (j = 0; j < m->nch; ++j) {
                int32_t want = pcm [i * m->nch + j];

                if (m->pcm_ready && local + i < m->frames)
                    want = m->pcm [(int) (local + i) * m->nch + j];

                if (call_out [(offset + i) * m->nch + j] != want)
                    dref_report_failure (e->block_index, e->num_terms - 1 - j, j,
                        e->sample_index + i, "pcm", call_out [(offset + i) * m->nch + j], want);
            }
    }

    dref_compare_pass_state (m, e);
}

// One WavpackUnpackSamples call, then reconcile every observation it produced.
static uint32_t dref_read_and_check (WavpackContext *wpc, dref_model *m, const dref_file *f,
    int32_t *outbuf, uint32_t frames, int instance, int is_chain)
{
    int mark = dref_obs_count;
    int64_t call_start = WavpackGetSampleIndex64 (wpc);
    uint32_t got;

    dref_active_instance = instance;
    got = WavpackUnpackSamples (wpc, outbuf, frames);

    while (mark < dref_obs_count) {
        const struct dref_obs_entry *e = &dref_obs [mark++];

        if (e->instance == instance && e->stream == 0)
            dref_process_entry (m, f, e, outbuf, got, call_start, is_chain);
    }

    return got;
}

//////////////////////////////////////////////////////////////////////////////
// High-level runners
//////////////////////////////////////////////////////////////////////////////

// Decode the remainder of an already-built and opened file, requesting 'chunks'
// cyclically.  All observations produced by each call are reconciled against the model.
static int dref_decode_file (WavpackContext *wpc, dref_model *m, const dref_file *f,
    const int *chunks, int num_chunks, int instance, int is_chain)
{
    int32_t out [DREF_MAXFRAMES * DREF_MAXCH];
    int ci = 0, total = 0, frame_budget = (int) f->total_samples;

    while (total < frame_budget) {
        int chunk = chunks [ci++ % num_chunks];

        if (chunk > frame_budget - total)
            chunk = frame_budget - total;

        if ((int) dref_read_and_check (wpc, m, f, out, (uint32_t) chunk, instance, is_chain) != chunk) {
            dref_report_failure (0, -1, -1, total, "frames-returned", 0, chunk);
            break;
        }

        total += chunk;
    }

    if (WavpackGetNumErrors (wpc))
        dref_report_failure (0, -1, -1, frame_budget, "num-errors", WavpackGetNumErrors (wpc), 0);

    return total;
}

// Build a one-block file, open it, decode it with the given chunk schedule.
static int dref_run_file (const dref_file *f, const int *chunks, int num_chunks, int is_chain)
{
    dref_model m;
    dref_mem mem;
    WavpackStreamReader64 reader;
    WavpackContext *wpc;
    char error [80];
    int total;

    memset (&m, 0, sizeof (m));
    memset (&mem, 0, sizeof (mem));
    memset (error, 0, sizeof (error));
    dref_obs_count = 0;

    mem.data = f->wire;
    mem.length = f->wire_length;
    dref_reader_init (&reader);
    wpc = WavpackOpenFileInputEx64 (&reader, &mem, NULL, error, 0, 0);

    if (!wpc) {
        printf ("DECORR_OPEN_FAILED %s\n", error);
        return -1;
    }

    total = dref_decode_file (wpc, &m, f, chunks, num_chunks, 0, is_chain);
    WavpackCloseFile (wpc);
    return total;
}

// Decode an entire pre-built file sequentially with the given chunk schedule.
static DREF_UNUSED int dref_decode_whole_file (const dref_file *f, const int *chunks, int num_chunks, int is_chain)
{
    dref_model m;
    dref_mem mem;
    WavpackStreamReader64 reader;
    WavpackContext *wpc;
    char error [80];
    int total;

    memset (&m, 0, sizeof (m));
    memset (&mem, 0, sizeof (mem));
    memset (error, 0, sizeof (error));
    dref_obs_count = 0;

    mem.data = f->wire;
    mem.length = f->wire_length;
    dref_reader_init (&reader);
    wpc = WavpackOpenFileInputEx64 (&reader, &mem, NULL, error, 0, 0);

    if (!wpc) {
        printf ("DECORR_OPEN_FAILED %s\n", error);
        return -1;
    }

    total = dref_decode_file (wpc, &m, f, chunks, num_chunks, 0, is_chain);
    WavpackCloseFile (wpc);
    return total;
}

// Public-seek test: decode the first few frames, seek to 'target' with
// WavpackSeekSample64(), then decode a chunk and verify that every observation (including a
// forced silent catch-up decode inside the seek) matches the model, which resets itself from
// the destination block's metadata on the backward jump.
static DREF_UNUSED int dref_run_seek (const dref_file *f, int64_t target, uint32_t after)
{
    dref_model m;
    dref_mem mem;
    WavpackStreamReader64 reader;
    WavpackContext *wpc;
    char error [80];
    int32_t out [DREF_MAXFRAMES * DREF_MAXCH];
    int64_t start;
    uint32_t got, avail;

    memset (&m, 0, sizeof (m));
    memset (&mem, 0, sizeof (mem));
    memset (error, 0, sizeof (error));
    dref_obs_count = 0;

    mem.data = f->wire;
    mem.length = f->wire_length;
    dref_reader_init (&reader);
    wpc = WavpackOpenFileInputEx64 (&reader, &mem, NULL, error, 0, 0);

    if (!wpc) {
        printf ("DECORR_SEEK_OPEN_FAILED %s\n", error);
        return -1;
    }

    // Leading decode (which also advances the model).
    dref_read_and_check (wpc, &m, f, out, 5, 0, 0);

    if (!WavpackSeekSample64 (wpc, target)) {
        dref_report_failure (0, -1, -1, target, "seek-failed", 0, 1);
        WavpackCloseFile (wpc);
        return -1;
    }

    if (WavpackGetSampleIndex64 (wpc) != target)
        dref_report_failure (0, -1, -1, target, "seek-index", (long) WavpackGetSampleIndex64 (wpc), (long) target);

    start = WavpackGetSampleIndex64 (wpc);
    avail = (uint32_t) (f->total_samples - start);

    if (after > avail)
        after = avail;

    // Process only the observations of the post-seek call; call_start is the seek position.
    {
        int mark = dref_obs_count;

        dref_active_instance = 0;
        got = WavpackUnpackSamples (wpc, out, after);

        while (mark < dref_obs_count) {
            const struct dref_obs_entry *e = &dref_obs [mark++];

            if (e->instance == 0 && e->stream == 0)
                dref_process_entry (&m, f, e, out, got, start, 0);
        }
    }

    if (WavpackGetNumErrors (wpc))
        dref_report_failure (0, -1, -1, target, "seek-errors", WavpackGetNumErrors (wpc), 0);

    WavpackCloseFile (wpc);
    return (int) got;
}

static DREF_UNUSED int dref_run_whole (const dref_plan *plan, const int32_t *model_pcm, int is_chain)
{
    dref_file f;
    int chunk, total;

    memset (&f, 0, sizeof (f));

    if (!dref_file_add_block (&f, plan, model_pcm) || !dref_file_finish (&f)) {
        dref_file_reset (&f);
        return -1;
    }

    chunk = plan->frames;
    total = dref_run_file (&f, &chunk, 1, is_chain);
    dref_file_reset (&f);
    return total;
}

static DREF_UNUSED int dref_run_interleaved (const dref_plan *plan, const int32_t *model_pcm, int is_chain)
{
    dref_file f;
    int pattern [3] = { 1, 7, 17 };
    int total;

    memset (&f, 0, sizeof (f));

    if (!dref_file_add_block (&f, plan, model_pcm) || !dref_file_finish (&f)) {
        dref_file_reset (&f);
        return -1;
    }

    total = dref_run_file (&f, pattern, 3, is_chain);
    dref_file_reset (&f);
    return total;
}

//////////////////////////////////////////////////////////////////////////////
// Plan helpers
//////////////////////////////////////////////////////////////////////////////

static void dref_plan_zero (dref_plan *p)
{
    memset (p, 0, sizeof (*p));
}

// Decode the plan with a fresh natural-time model, initialising each pass from the same
// representable metadata values the builder will store, and write the resulting PCM.
static void dref_model_pcm (const dref_plan *plan, int32_t *pcm)
{
    dref_block blk;
    dref_model m;
    int i, j;

    memset (&blk, 0, sizeof (blk));
    blk.block_index = plan->block_index;
    blk.frames = plan->frames;
    blk.nch = plan->nch;
    blk.bits = plan->bits;

    for (i = 0; i < plan->frames; ++i)
        for (j = 0; j < plan->nch; ++j)
            blk.residuals [i * plan->nch + j] = plan->residuals [i * plan->nch + j];

    memset (&m, 0, sizeof (m));
    m.block_index = plan->block_index;
    m.frames = plan->frames;
    m.nch = plan->nch;
    m.pos = 0;
    m.nterms = plan->nterms;
    m.source = &blk;
    m.valid = 1;

    for (i = 0; i < plan->nterms; ++i) {
        const struct dref_plan_term *t = &plan->terms [i];
        struct dref_pass *ps = &m.pass [i];
        int k;

        ps->term = t->term;
        ps->delta = t->delta;

        if (ps->term == 0)
            continue;

        // Only terms inside the stored weight/history ranges are recovered by the decoder;
        // the omitted tail keeps the zeroed defaults that the block format requires.
        if (i < plan->weight_count) {
            ps->weight_A = dref_restore_weight (dref_store_weight (t->weight_A));
            ps->weight_B = dref_restore_weight (dref_store_weight (t->weight_B));
        }

        if (i >= plan->sample_count) {
            if (t->term > MAX_TERM)
                ps->hist_len = 2;
            else if (t->term > 0 && t->term <= MAX_TERM)
                ps->hist_len = t->term;

            continue;
        }

        if (t->term > MAX_TERM) {
            ps->hist_A [0] = dref_wp_exp2s (dref_wp_log2s (t->samples_A [1]));
            ps->hist_A [1] = dref_wp_exp2s (dref_wp_log2s (t->samples_A [0]));
            ps->hist_B [0] = dref_wp_exp2s (dref_wp_log2s (t->samples_B [1]));
            ps->hist_B [1] = dref_wp_exp2s (dref_wp_log2s (t->samples_B [0]));
            ps->hist_len = 2;
        }
        else if (t->term < 0) {
            ps->prev_A = dref_wp_exp2s (dref_wp_log2s (t->prev_A));
            ps->prev_B = dref_wp_exp2s (dref_wp_log2s (t->prev_B));
        }
        else {
            for (k = 0; k < t->term; ++k) {
                ps->hist_A [k] = dref_wp_exp2s (dref_wp_log2s (t->samples_A [k]));
                ps->hist_B [k] = dref_wp_exp2s (dref_wp_log2s (t->samples_B [k]));
            }

            ps->hist_len = t->term;
        }
    }

    dref_decode_chunk (&m, 0, plan->frames, pcm, 0);
}

static void dref_print_counts (void)
{
    int term;

    for (term = -3; term <= 18; ++term)
        if (term != 0 && (term <= MAX_TERM || term == 17 || term == 18))
            printf ("decorr term %2d: compared %lld frames\n", term,
                (long long) dref_term_frames [dref_term_slot (term)]);

    printf ("multi-level chain: compared %lld frames\n", (long long) dref_chain_frames);
    printf ("arithmetic checks: %d\n", dref_checks);
}

#endif // DECORR_COMMON_H
