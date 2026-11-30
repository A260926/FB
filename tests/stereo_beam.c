////////////////////////////////////////////////////////////////////////////
//                           **** ADPCM-XQ ****                           //
//                  Xtreme Quality ADPCM Encoder/Decoder                  //
//                    Copyright (c) 2024 David Bryant.                    //
//                          All Rights Reserved.                          //
//      Distributed under the BSD Software License (see license.txt)      //
////////////////////////////////////////////////////////////////////////////

// Tests for the optional joint stereo beam search (adpcm-stereo.c). The test
// side re-derives every result with its own IMA reconstruction / noise-shaping
// recursion and its own layer-by-layer beam implementation, then compares that
// independent answer against the production encoder and the stock decoder.
// There is no main(): task_support/driver.c drives the registered cases.

#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "task_support/check.h"
#include "adpcm-lib.h"
#include "adpcm-lib-internal.h"

/* ----------------------------- test-side IMA core ----------------------------- */

static const uint16_t t_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
    34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
    724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
    3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};
static const int t_index_table[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

#define T_CLIP(d,lo,hi) do { if ((d)>(hi)) (d)=(hi); else if ((d)<(lo)) (d)=(lo); } while (0)
#define T_MAX_DEPTH 8

struct t_chan { int32_t pcmdata, shaping_weight, error; int index; };
struct t_node {
    struct t_chan chan[2];
    uint64_t cost;
    uint8_t path[T_MAX_DEPTH];
    int plen;
};

static int32_t t_noise_shape (struct t_chan *c, int32_t sample)
{
    int32_t temp = -((c->shaping_weight * c->error + 512) >> 10);

    if (c->shaping_weight < 0 && temp) {
        if (temp == c->error)
            temp = (temp < 0) ? temp + 1 : temp - 1;

        c->error = -sample;
        sample += temp;
    }
    else
        c->error = -(sample += temp);

    return sample;
}

/* One standard 4-bit IMA step; returns reconstruction error vs shaped target. */
static int32_t t_apply (struct t_chan *c, int nibble, int32_t raw, int shaping)
{
    int32_t target = shaping ? t_noise_shape (c, raw) : raw;
    uint16_t step = t_step_table [c->index];
    uint16_t delta = step >> 3;

    if (nibble & 1) delta += step >> 2;
    if (nibble & 2) delta += step >> 1;
    if (nibble & 4) delta += step;

    if (nibble & 8)
        c->pcmdata -= delta;
    else
        c->pcmdata += delta;

    T_CLIP(c->pcmdata, -32768, 32767);
    c->index += t_index_table [nibble & 7];
    T_CLIP(c->index, 0, 88);

    if (shaping)
        c->error += c->pcmdata;

    return c->pcmdata - target;
}

/* Plain decoder-style reconstruction (no shaping), for bitstream checks. */
static int32_t t_reconstruct (struct t_chan *c, int nibble)
{
    uint16_t step = t_step_table [c->index];
    uint16_t delta = step >> 3;

    if (nibble & 1) delta += step >> 2;
    if (nibble & 2) delta += step >> 1;
    if (nibble & 4) delta += step;

    if (nibble & 8)
        c->pcmdata -= delta;
    else
        c->pcmdata += delta;

    T_CLIP(c->pcmdata, -32768, 32767);
    c->index += t_index_table [nibble & 7];
    T_CLIP(c->index, 0, 88);
    return c->pcmdata;
}

static int t_node_cmp (const void *pa, const void *pb)
{
    const struct t_node *a = (const struct t_node *) pa;
    const struct t_node *b = (const struct t_node *) pb;
    int k;

    if (a->cost < b->cost) return -1;
    if (a->cost > b->cost) return 1;

    for (k = 0; k < a->plen; ++k) {
        if (a->path [k] < b->path [k]) return -1;
        if (a->path [k] > b->path [k]) return 1;
    }

    return 0;
}

/* Independent layer-by-layer beam. "body" has n encoded frames (the header is
 * already consumed); init carries the post-header L/R state. Writes n pairs.
 * The first fan-out (one state -> 256 pairs) is retained in full; only from the
 * second layer onward are competing paths capped at "width", matching the
 * production search's pruning contract independently via full per-layer sorts. */
static void t_beam (const int16_t *body, int n, const struct t_chan init[2],
    int width, int depth, int side_weight, int shaping, uint8_t *out)
{
    struct t_node *ring[2];
    struct t_node *gen;
    struct t_chan live[2];
    int i;

    ring[0] = malloc (sizeof (struct t_node) * 256);
    ring[1] = malloc (sizeof (struct t_node) * 256);
    gen = malloc (sizeof (struct t_node) * 256 * 256);
    live[0] = init[0];
    live[1] = init[1];

    for (i = 0; i < n; ++i) {
        int horizon = depth > n - i ? n - i : depth;
        int layer, rc = 1;

        ring[0][0].chan[0] = live[0];
        ring[0][0].chan[1] = live[1];
        ring[0][0].cost = 0;
        ring[0][0].plen = 0;

        for (layer = 0; layer < horizon; ++layer) {
            int src = layer & 1, dst = (layer + 1) & 1, g = 0, s, p, keep;

            for (s = 0; s < rc; ++s)
                for (p = 0; p < 256; ++p) {
                    struct t_node trial = ring[src][s];
                    int32_t eL = t_apply (&trial.chan[0], p >> 4, body [(i + layer) * 2], shaping);
                    int32_t eR = t_apply (&trial.chan[1], p & 15, body [(i + layer) * 2 + 1], shaping);
                    int64_t sum = (int64_t) eL + eR;
                    int64_t diff = (int64_t) eL - eR;

                    trial.cost += (uint64_t) (sum * sum + (int64_t) side_weight * diff * diff);
                    trial.path [layer] = (uint8_t) p;
                    trial.plen = layer + 1;
                    gen [g++] = trial;
                }

            qsort (gen, (size_t) g, sizeof (struct t_node), t_node_cmp);

            /* the complete first fan-out is kept; later layers cap at width */
            keep = (layer == 0) ? g : (g < width ? g : width);
            memcpy (ring[dst], gen, (size_t) keep * sizeof (struct t_node));
            rc = keep;
        }

        out [i] = ring[horizon & 1][0].path [0];
        t_apply (&live[0], out [i] >> 4, body [i * 2], shaping);
        t_apply (&live[1], out [i] & 15, body [i * 2 + 1], shaping);
    }

    free (ring[0]);
    free (ring[1]);
    free (gen);
}

/* Independent per-channel greedy: each channel minimizes its own squared error
 * for the current frame with no joint term. Writes n pairs. */
static void t_greedy (const int16_t *body, int n, const struct t_chan init[2],
    int shaping, uint8_t *out)
{
    struct t_chan live[2];
    int i;

    live[0] = init[0];
    live[1] = init[1];

    for (i = 0; i < n; ++i) {
        int ch, pair = 0;

        for (ch = 0; ch < 2; ++ch) {
            int nib, best = 0;
            int64_t best_err = (int64_t) 1 << 60;

            for (nib = 0; nib < 16; ++nib) {
                struct t_chan trial = live[ch];
                int32_t e = t_apply (&trial, nib, body [i * 2 + ch], shaping);
                int64_t ee = (int64_t) e * e;

                if (ee < best_err) {
                    best_err = ee;
                    best = nib;
                }
            }

            pair |= best << (4 * (1 - ch));
        }

        out [i] = (uint8_t) pair;
        t_apply (&live[0], pair >> 4, body [i * 2], shaping);
        t_apply (&live[1], pair & 15, body [i * 2 + 1], shaping);
    }
}

/* Pull the committed (L<<4|R) pair sequence straight out of the interleaved
 * 4-byte-per-channel chunk region of a stereo 4-bit block (header skipped). */
static void extract_pairs (const uint8_t *block, int n, uint8_t *pairs)
{
    const uint8_t *p = block + 8;     /* 2 channel headers * 4 bytes */
    int i;

    for (i = 0; i < n; ++i) {
        int j = i / 2;
        uint8_t byteL = p [(j & ~3) * 2 + (j & 3)];
        uint8_t byteR = p [(j & ~3) * 2 + 4 + (j & 3)];
        int low = i & 1;
        int nibL = low ? byteL >> 4 : byteL & 15;
        int nibR = low ? byteR >> 4 : byteR & 15;

        pairs [i] = (uint8_t) ((nibL << 4) | nibR);
    }
}

/* Seed test-side channels from the production block header. */
static void seed_from_header (const uint8_t *block, struct t_chan init[2], int shaping_weight)
{
    int ch;

    for (ch = 0; ch < 2; ++ch) {
        const uint8_t *h = block + ch * 4;
        init [ch].pcmdata = (int16_t) (h[0] | (h[1] << 8));
        init [ch].index = h[2];
        init [ch].shaping_weight = shaping_weight;
        init [ch].error = 0;
    }
}

/* ----------------------------- hardcoded material ----------------------------- */

/* 9 stereo frames; the weighted joint first pair provably differs from running
 * the two channels through their own independent greedy choice. */
static const int16_t k_diverge[18] = {
    9536, 2229, 337, 2795, -6164, 7997, 3314, 3574, -7248, 9475,
    4554, -8230, 6836, 1975, 6696, 5631, 3155, -794
};

/* 4 stereo frames with an exact first-frame cost tie (pairs 0x90 / 0xa0). */
static const int16_t k_tie[8] = {
    -7556, -3557, -9525, -1203, -2992, 2582, 6872, -9458
};

/* 10 stereo frames of rail-to-rail swings forcing high indices / saturation. */
static const int16_t k_satL[10] = { 32000, 32767, -32768, -32768, 32767, 32767, -32768, 0, 32767, -32768 };
static const int16_t k_satR[10] = { -32000, -32768, 32767, 32767, -32768, 0, -32768, 32767, 0, 32767 };

static void make_sat (int16_t *pcm)
{
    int i;

    for (i = 0; i < 10; ++i) {
        pcm [i * 2] = k_satL [i];
        pcm [i * 2 + 1] = k_satR [i];
    }
}

/* ================================ search group ================================ */

/* The independent test-side beam must reproduce the production pair sequence
 * exactly, with noise shaping off and with static shaping. */
static int search_matches_production (void)
{
    int shaped;

    for (shaped = 0; shaped <= 1; ++shaped) {
        int mode = shaped ? NOISE_SHAPING_STATIC : NOISE_SHAPING_OFF;
        void *ctx = adpcm_create_context (2, 48000, 0, mode);
        uint8_t block[64], prod[8], model[8];
        struct t_chan init[2];
        size_t bytes = 0;
        int i;

        TASK_CHECK (ctx != NULL);
        TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
        TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, k_diverge, 9) == 1);

        extract_pairs (block, 8, prod);
        seed_from_header (block, init, shaped ? 1024 : 0);
        t_beam (k_diverge + 2, 8, init, 8, 3, 4, shaped, model);

        for (i = 0; i < 8; ++i)
            TASK_CHECK (model [i] == prod [i]);

        adpcm_free_context (ctx);
    }

    return 0;
}

/* Weighted joint optimum vs two independent greedy optima: different first
 * pair, and the later committed decisions are checked individually. */
static int search_weighted_vs_independent (void)
{
    void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    uint8_t block[64], beam[8], greedy[8];
    struct t_chan init[2];
    size_t bytes = 0;
    int later = 0, i;

    TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, k_diverge, 9) == 1);

    extract_pairs (block, 8, beam);
    seed_from_header (block, init, 0);
    t_greedy (k_diverge + 2, 8, init, 0, greedy);

    TASK_CHECK (beam [0] == 0xe0);          /* weighted joint choice */
    TASK_CHECK (greedy [0] == 0xf0);        /* independent per-channel choice */
    TASK_CHECK (beam [0] != greedy [0]);

    /* specific later decisions, not just an aggregate error */
    TASK_CHECK (beam [1] == 0xb1 && greedy [1] == 0xa1);
    TASK_CHECK (beam [2] == 0x49 && greedy [2] == 0x39);
    TASK_CHECK (beam [6] == 0x80 && greedy [6] == 0x00);

    for (i = 0; i < 8; ++i)
        if (beam [i] != greedy [i])
            later++;

    TASK_CHECK (later == 5);

    adpcm_free_context (ctx);
    return 0;
}

/* Asymmetric channels: the two streams are unrelated, and the L and R nibble
 * streams of the result genuinely differ. */
static int search_asymmetric (void)
{
    void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    uint8_t block[64], pairs[8];
    size_t bytes = 0;
    int differ = 0, i;

    TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, k_diverge, 9) == 1);
    extract_pairs (block, 8, pairs);

    for (i = 0; i < 8; ++i)
        if ((pairs [i] >> 4) != (pairs [i] & 15))
            differ = 1;

    TASK_CHECK (differ);
    adpcm_free_context (ctx);
    return 0;
}

/* Identical L/R input must drive both channels to the same nibble every frame. */
static int search_in_phase (void)
{
    int16_t pcm[20];
    void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    uint8_t block[64], prod[9], model[9];
    struct t_chan init[2];
    size_t bytes = 0;
    int i;

    for (i = 0; i < 10; ++i) {
        int v = (i * 997 % 20001) - 10000;
        pcm [i * 2] = (int16_t) v;
        pcm [i * 2 + 1] = (int16_t) v;
    }

    TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, pcm, 10) == 1);
    extract_pairs (block, 9, prod);
    seed_from_header (block, init, 0);
    t_beam (pcm + 2, 9, init, 8, 3, 4, 0, model);

    for (i = 0; i < 9; ++i) {
        TASK_CHECK ((prod [i] >> 4) == (prod [i] & 15));
        TASK_CHECK (model [i] == prod [i]);
    }

    adpcm_free_context (ctx);
    return 0;
}

/* Opposite-phase input encodes deterministically and still matches the model;
 * its nibbles must not collapse to identical L/R pairs. */
static int search_anti_phase (void)
{
    int16_t pcm[20];
    void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    uint8_t block[64], prod[9], model[9];
    struct t_chan init[2];
    size_t bytes = 0;
    int differ = 0, i;

    for (i = 0; i < 10; ++i) {
        int v = (i * 997 % 20001) - 10000;
        pcm [i * 2] = (int16_t) v;
        pcm [i * 2 + 1] = (int16_t) (-v);
    }

    TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, pcm, 10) == 1);
    extract_pairs (block, 9, prod);
    seed_from_header (block, init, 0);
    t_beam (pcm + 2, 9, init, 8, 3, 4, 0, model);

    for (i = 0; i < 9; ++i) {
        TASK_CHECK (model [i] == prod [i]);
        if ((prod [i] >> 4) != (prod [i] & 15))
            differ = 1;
    }

    TASK_CHECK (differ);
    adpcm_free_context (ctx);
    return 0;
}

/* Rail-to-rail material reaches saturated reconstruction and matches the model. */
static int search_saturation (void)
{
    int16_t pcm[20];
    int16_t decoded[40];
    void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    uint8_t block[64], prod[9], model[9];
    struct t_chan init[2];
    size_t bytes = 0;
    int rails = 0, i, dn;

    make_sat (pcm);
    TASK_CHECK (adpcm_set_stereo_beam (ctx, 64, 8, 4) == 1);
    TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, pcm, 10) == 1);
    TASK_CHECK (block [2] >= 80 && block [6] >= 80);     /* high step index */

    extract_pairs (block, 9, prod);
    seed_from_header (block, init, 0);
    t_beam (pcm + 2, 9, init, 64, 8, 4, 0, model);

    for (i = 0; i < 9; ++i)
        TASK_CHECK (model [i] == prod [i]);

    dn = adpcm_decode_block (decoded, block, bytes, 2);
    TASK_CHECK (dn >= 10);

    for (i = 0; i < 20; ++i)
        if (decoded [i] == 32767 || decoded [i] == -32768)
            rails++;

    TASK_CHECK (rails > 0);
    adpcm_free_context (ctx);
    return 0;
}

/* Exact first-frame cost tie is resolved by lexicographic pair order. */
static int search_tie_lexicographic (void)
{
    void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    uint8_t block[32], prod[3], model[3];
    struct t_chan init[2];
    struct t_chan scratch[2];
    int64_t best = (int64_t) 1 << 62;
    int winners[256], nwinners = 0, lexmin = 256, p, has90 = 0, hasa0 = 0;
    size_t bytes = 0;

    TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, k_tie, 4) == 1);
    seed_from_header (block, init, 0);

    /* enumerate every first-frame pair cost directly from the header state */
    for (p = 0; p < 256; ++p) {
        int64_t cost;
        int32_t eL, eR, sum, diff;

        scratch [0] = init [0];
        scratch [1] = init [1];
        eL = t_apply (&scratch[0], p >> 4, k_tie [2], 0);
        eR = t_apply (&scratch[1], p & 15, k_tie [3], 0);
        sum = eL + eR;
        diff = eL - eR;
        cost = (int64_t) sum * sum + 4 * (int64_t) diff * diff;

        if (cost < best) {
            best = cost;
            nwinners = 1;
            winners [0] = p;
        }
        else if (cost == best)
            winners [nwinners++] = p;
    }

    TASK_CHECK (nwinners >= 2);

    for (p = 0; p < nwinners; ++p) {
        if (winners [p] == 0x90) has90 = 1;
        if (winners [p] == 0xa0) hasa0 = 1;
        if (winners [p] < lexmin)
            lexmin = winners [p];
    }

    TASK_CHECK (has90 && hasa0);

    extract_pairs (block, 3, prod);
    t_beam (k_tie + 2, 3, init, 8, 3, 4, 0, model);

    TASK_CHECK (prod [0] == lexmin);       /* production takes the lex-smallest */
    TASK_CHECK (prod [0] == 0x90);
    TASK_CHECK (model [0] == prod [0]);

    adpcm_free_context (ctx);
    return 0;
}

/* Width 1 keeps a single survivor; its sequence is reproducible by the model
 * and demonstrably narrower than a width-64 search. */
static int search_width_one (void)
{
    uint8_t b1[64], b64[64], p1[8], p64[8], model[8];
    struct t_chan init[2];
    size_t bytes = 0;
    void *c1 = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    void *c64 = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    int diffs = 0, i;

    TASK_CHECK (adpcm_set_stereo_beam (c1, 1, 3, 4) == 1);
    TASK_CHECK (adpcm_set_stereo_beam (c64, 64, 3, 4) == 1);
    TASK_CHECK (adpcm_encode_block (c1, b1, &bytes, k_diverge, 9) == 1);
    bytes = 0;
    TASK_CHECK (adpcm_encode_block (c64, b64, &bytes, k_diverge, 9) == 1);

    extract_pairs (b1, 8, p1);
    extract_pairs (b64, 8, p64);
    seed_from_header (b1, init, 0);
    t_beam (k_diverge + 2, 8, init, 1, 3, 4, 0, model);

    for (i = 0; i < 8; ++i) {
        TASK_CHECK (model [i] == p1 [i]);
        if (p1 [i] != p64 [i])
            diffs++;
    }

    TASK_CHECK (diffs > 0);
    adpcm_free_context (c1);
    adpcm_free_context (c64);
    return 0;
}

/* At the block tail the lookahead shortens to the remaining real frames and
 * never reads or fabricates past-block PCM; the model (which bounds its own
 * horizon the same way) still matches production exactly. */
static int search_truncated_lookahead (void)
{
    static const int frames[] = { 2, 8, 9 };
    int k;

    for (k = 0; k < 3; ++k) {
        int n = frames [k], body = n - 1;
        int16_t pcm[18];
        uint8_t block[64], prod[9], model[9];
        struct t_chan init[2];
        size_t bytes = 0;
        void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
        int i;

        for (i = 0; i < n * 2; ++i)
            pcm [i] = (int16_t) ((i * 131 % 977) - 488);

        TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
        TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, pcm, n) == 1);

        extract_pairs (block, body, prod);
        seed_from_header (block, init, 0);
        t_beam (pcm + 2, body, init, 8, 3, 4, 0, model);

        for (i = 0; i < body; ++i)
            TASK_CHECK (model [i] == prod [i]);

        adpcm_free_context (ctx);
    }

    return 0;
}

/* =============================== bitstream group =============================== */

/* Nibbles pulled straight from the interleaved 4-byte regions, fed through both
 * a local IMA recursion and the stock decoder, must agree for every real frame,
 * across the required short-tail sizes (padding never counted as real PCM). */
static int bitstream_decode_agrees (void)
{
    static const int frames[] = { 2, 8, 9, 10, 65 };
    int k;

    for (k = 0; k < 5; ++k) {
        int n = frames [k], body = n - 1;
        int16_t pcm[130], decoded[130];
        uint8_t block[128], pairs[64];
        struct t_chan local[2];
        size_t bytes = 0;
        int dn, cap, ch, i;
        void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);

        for (i = 0; i < n * 2; ++i)
            pcm [i] = (int16_t) ((i * 709 % 12001) - 6000);

        TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
        TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, pcm, n) == 1);
        TASK_CHECK (bytes == (size_t) adpcm_sample_count_to_block_size (n, 2, 4));

        /* standard, sanitized header layout */
        for (ch = 0; ch < 2; ++ch) {
            const uint8_t *h = block + ch * 4;
            int16_t head = (int16_t) (h[0] | (h[1] << 8));

            TASK_CHECK (head == pcm [ch]);
            TASK_CHECK (h[2] >= 0 && h[2] <= 88);
            TASK_CHECK (h[3] == 0);
        }

        dn = adpcm_decode_block (decoded, block, bytes, 2);
        TASK_CHECK (dn >= n);                  /* capacity may include padding   */
        cap = dn;

        /* local recursion driven by the extracted interleaved nibbles */
        extract_pairs (block, body, pairs);
        seed_from_header (block, local, 0);

        TASK_CHECK (decoded [0] == local[0].pcmdata);
        TASK_CHECK (decoded [1] == local[1].pcmdata);

        for (i = 0; i < body; ++i) {
            int32_t rL = t_reconstruct (&local[0], pairs [i] >> 4);
            int32_t rR = t_reconstruct (&local[1], pairs [i] & 15);

            TASK_CHECK (rL == decoded [(i + 1) * 2]);
            TASK_CHECK (rR == decoded [(i + 1) * 2 + 1]);
        }

        /* only the first n real frames are trusted; padding is not PCM */
        TASK_CHECK (n <= cap);
        adpcm_free_context (ctx);
    }

    return 0;
}

/* The emitted stream is plain 4-bit IMA: a stock decoder round-trips the header
 * sample and stays in range over a full 65-frame block. */
static int bitstream_standard_roundtrip (void)
{
    int16_t pcm[130], decoded[130];
    uint8_t block[128];
    size_t bytes = 0;
    void *ctx = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    int i, dn;

    for (i = 0; i < 130; ++i)
        pcm [i] = (int16_t) ((i * 991 % 16001) - 8000);

    TASK_CHECK (adpcm_set_stereo_beam (ctx, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_encode_block (ctx, block, &bytes, pcm, 65) == 1);

    dn = adpcm_decode_block (decoded, block, bytes, 2);
    TASK_CHECK (dn == 65);
    TASK_CHECK (decoded [0] == pcm [0] && decoded [1] == pcm [1]);

    for (i = 0; i < 130; ++i)
        TASK_CHECK (decoded [i] >= -32768 && decoded [i] <= 32767);

    adpcm_free_context (ctx);
    return 0;
}

/* ================================ history group =============================== */

/* Static shaping actively changes the result and the shaped model matches the
 * shaped production stream; shaping-off on the same input gives different bytes. */
static int history_static_shaping (void)
{
    int16_t pcm[18];
    uint8_t flat[64], shaped[64], fp[8], sp[8], model[8];
    struct t_chan init[2];
    size_t bytes = 0;
    void *cf = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    void *cs = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_STATIC);
    int differ = 0, i;

    memcpy (pcm, k_diverge, sizeof pcm);
    adpcm_set_shaping_weight (cs, 1.0);

    TASK_CHECK (adpcm_set_stereo_beam (cf, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_set_stereo_beam (cs, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_encode_block (cf, flat, &bytes, pcm, 9) == 1);
    bytes = 0;
    TASK_CHECK (adpcm_encode_block (cs, shaped, &bytes, pcm, 9) == 1);
    TASK_CHECK (memcmp (flat, shaped, bytes) != 0);

    extract_pairs (flat, 8, fp);
    extract_pairs (shaped, 8, sp);
    seed_from_header (shaped, init, 1024);
    t_beam (pcm + 2, 8, init, 8, 3, 4, 1, model);

    for (i = 0; i < 8; ++i) {
        TASK_CHECK (model [i] == sp [i]);
        if (fp [i] != sp [i])
            differ = 1;
    }

    TASK_CHECK (differ);
    adpcm_free_context (cf);
    adpcm_free_context (cs);
    return 0;
}

static void pseudo_pcm (int16_t *pcm, int n, unsigned seed)
{
    unsigned rs = seed;
    int i;

    for (i = 0; i < n * 2; ++i) {
        rs ^= rs << 13;
        rs ^= rs >> 17;
        rs ^= rs << 5;
        pcm [i] = (int16_t) (rs % 20001) - 10000;
    }
}

/* Across consecutive blocks the committed step index is carried into the next
 * header, and a continued context therefore differs from a fresh one. */
static int history_two_blocks (void)
{
    int16_t a[130], b[130];
    uint8_t k1[128], k2[128], f2[128];
    size_t bytes = 0;
    void *cont = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_STATIC);
    void *fresh = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_STATIC);
    struct adpcm_context *ic;
    int savedL, savedR;

    pseudo_pcm (a, 65, 11);
    pseudo_pcm (b, 65, 23);
    adpcm_set_shaping_weight (cont, 0.8);
    adpcm_set_shaping_weight (fresh, 0.8);
    TASK_CHECK (adpcm_set_stereo_beam (cont, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_set_stereo_beam (fresh, 8, 3, 4) == 1);

    TASK_CHECK (adpcm_encode_block (cont, k1, &bytes, a, 65) == 1);
    ic = (struct adpcm_context *) cont;
    savedL = ic->channels [0].index;
    savedR = ic->channels [1].index;

    TASK_CHECK (adpcm_encode_block (cont, k2, &bytes, b, 65) == 1);
    TASK_CHECK (k2 [2] == savedL && k2 [6] == savedR);     /* indices carried */

    TASK_CHECK (adpcm_encode_block (fresh, f2, &bytes, b, 65) == 1);
    TASK_CHECK (memcmp (k2, f2, bytes) != 0);              /* history matters */

    adpcm_free_context (cont);
    adpcm_free_context (fresh);
    return 0;
}

/* Toggling the beam off and back on in lockstep keeps two contexts identical,
 * and a re-enabled beam differs from a context left in stock mode. */
static int history_switch (void)
{
    int16_t a[130], b[130], c[130];
    uint8_t x[3][128], y[3][128], stayed[128];
    size_t bytes = 0;
    void *X = adpcm_create_context (2, 48000, 3, NOISE_SHAPING_STATIC);
    void *Y = adpcm_create_context (2, 48000, 3, NOISE_SHAPING_STATIC);
    void *Z = adpcm_create_context (2, 48000, 3, NOISE_SHAPING_STATIC);

    pseudo_pcm (a, 65, 11);
    pseudo_pcm (b, 65, 23);
    pseudo_pcm (c, 65, 37);
    adpcm_set_shaping_weight (X, 0.8);
    adpcm_set_shaping_weight (Y, 0.8);
    adpcm_set_shaping_weight (Z, 0.8);

    adpcm_set_stereo_beam (X, 8, 3, 4);
    adpcm_set_stereo_beam (Y, 8, 3, 4);
    adpcm_set_stereo_beam (Z, 8, 3, 4);

    adpcm_encode_block (X, x[0], &bytes, a, 65);
    adpcm_encode_block (Y, y[0], &bytes, a, 65);
    adpcm_encode_block (Z, x[0], &bytes, a, 65);

    adpcm_set_stereo_beam (X, 0, 0, 0);
    adpcm_set_stereo_beam (Y, 0, 0, 0);
    adpcm_set_stereo_beam (Z, 0, 0, 0);
    adpcm_encode_block (X, x[1], &bytes, b, 65);
    adpcm_encode_block (Y, y[1], &bytes, b, 65);
    adpcm_encode_block (Z, stayed, &bytes, b, 65);   /* Z stays off afterwards */

    adpcm_set_stereo_beam (X, 8, 3, 4);
    adpcm_set_stereo_beam (Y, 8, 3, 4);
    adpcm_encode_block (X, x[2], &bytes, c, 65);
    adpcm_encode_block (Y, y[2], &bytes, c, 65);
    adpcm_encode_block (Z, stayed, &bytes, c, 65);   /* stock encoding of c */

    TASK_CHECK (memcmp (x[0], y[0], bytes) == 0);
    TASK_CHECK (memcmp (x[1], y[1], bytes) == 0);
    TASK_CHECK (memcmp (x[2], y[2], bytes) == 0);
    TASK_CHECK (memcmp (x[2], stayed, bytes) != 0);  /* beam really resumed */

    adpcm_free_context (X);
    adpcm_free_context (Y);
    adpcm_free_context (Z);
    return 0;
}

/* Two contexts used interleaved produce exactly the blocks they produce when
 * run alone: their working states never alias. */
static int history_two_instances (void)
{
    int16_t a[130], b[130];
    uint8_t A1[128], A2[128], B1[128], B2[128], L1[128], L2[128], M1[128], M2[128];
    size_t bytes = 0;
    void *A = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    void *B = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    void *L = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    void *M = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);

    pseudo_pcm (a, 65, 11);
    pseudo_pcm (b, 65, 23);
    adpcm_set_stereo_beam (A, 8, 3, 4);
    adpcm_set_stereo_beam (B, 8, 3, 4);
    adpcm_set_stereo_beam (L, 8, 3, 4);
    adpcm_set_stereo_beam (M, 8, 3, 4);

    /* interleaved */
    adpcm_encode_block (A, A1, &bytes, a, 65);
    adpcm_encode_block (B, B1, &bytes, b, 65);
    adpcm_encode_block (A, A2, &bytes, b, 65);
    adpcm_encode_block (B, B2, &bytes, a, 65);

    /* same per-instance block sequences, alone */
    adpcm_encode_block (L, L1, &bytes, a, 65);
    adpcm_encode_block (M, M1, &bytes, b, 65);
    adpcm_encode_block (L, L2, &bytes, b, 65);
    adpcm_encode_block (M, M2, &bytes, a, 65);

    TASK_CHECK (memcmp (A1, L1, bytes) == 0 && memcmp (A2, L2, bytes) == 0);
    TASK_CHECK (memcmp (B1, M1, bytes) == 0 && memcmp (B2, M2, bytes) == 0);

    adpcm_free_context (A);
    adpcm_free_context (B);
    adpcm_free_context (L);
    adpcm_free_context (M);
    return 0;
}

/* Rejected configuration and bit-width requests return 0, leave the prior
 * settings intact, and never write output or mutate the committed state. */
static int history_rejections_preserved (void)
{
    int16_t pcm[130];
    uint8_t clean[128], dirty[128], ref[128];
    size_t bytes = 0, sentinel = 99;
    void *beam = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    void *pristine = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_OFF);
    void *mono = adpcm_create_context (1, 48000, 0, NOISE_SHAPING_OFF);
    void *dyn = adpcm_create_context (2, 48000, 0, NOISE_SHAPING_DYNAMIC);

    pseudo_pcm (pcm, 65, 5);

    /* eligibility rejections */
    TASK_CHECK (adpcm_set_stereo_beam (mono, 1, 1, 1) == 0);
    TASK_CHECK (adpcm_set_stereo_beam (dyn, 1, 1, 1) == 0);
    TASK_CHECK (adpcm_set_stereo_beam (beam, 65, 1, 1) == 0);
    TASK_CHECK (adpcm_set_stereo_beam (beam, 0, 1, 1) == 0);   /* mixed zero is not "off" */
    TASK_CHECK (adpcm_set_stereo_beam (beam, 1, 9, 1) == 0);
    TASK_CHECK (adpcm_set_stereo_beam (beam, 1, 1, 9) == 0);
    TASK_CHECK (adpcm_set_stereo_beam (beam, 1, 1, 0) == 0);

    TASK_CHECK (adpcm_set_stereo_beam (beam, 8, 3, 4) == 1);
    TASK_CHECK (adpcm_set_stereo_beam (pristine, 8, 3, 4) == 1);

    /* non-4-bit width is rejected before any output or state change */
    memset (dirty, 0xAB, sizeof dirty);
    TASK_CHECK (adpcm_encode_block_ex (beam, dirty, &sentinel, pcm, 65, 3) == 0);
    TASK_CHECK (sentinel == 99);

    /* the rejected call left the beam fully functional and state untouched */
    TASK_CHECK (adpcm_encode_block (beam, dirty, &bytes, pcm, 65) == 1);
    TASK_CHECK (adpcm_encode_block (pristine, ref, &bytes, pcm, 65) == 1);
    TASK_CHECK (memcmp (dirty, ref, bytes) == 0);

    /* and the next block also matches a pristine continued context */
    pseudo_pcm (pcm, 65, 9);
    TASK_CHECK (adpcm_encode_block (beam, dirty, &bytes, pcm, 65) == 1);
    TASK_CHECK (adpcm_encode_block (pristine, clean, &bytes, pcm, 65) == 1);
    TASK_CHECK (memcmp (dirty, clean, bytes) == 0);

    adpcm_free_context (beam);
    adpcm_free_context (pristine);
    adpcm_free_context (mono);
    adpcm_free_context (dyn);
    return 0;
}

/* With the feature off (including enable-then-disable), every code width, the
 * original lookahead flags and dynamic shaping emit byte-identical output to a
 * context that never had the feature enabled. */
static int history_default_bytes_unchanged (void)
{
    static const int modes[3] = { NOISE_SHAPING_OFF, NOISE_SHAPING_STATIC, NOISE_SHAPING_DYNAMIC };
    int16_t pcm[130];
    int m, bps;

    pseudo_pcm (pcm, 65, 17);

    for (m = 0; m < 3; ++m)
        for (bps = 2; bps <= 5; ++bps) {
            uint8_t plain[128], toggled[128];
            size_t n1 = 0, n2 = 0;
            void *p = adpcm_create_context (2, 48000, 3, modes [m]);
            void *t = adpcm_create_context (2, 48000, 3, modes [m]);

            TASK_CHECK (adpcm_encode_block_ex (p, plain, &n1, pcm, 65, bps) == 1);

            /* dynamic shaping is ineligible for the beam, so it can only be
             * checked off; the other modes exercise enable-then-disable */
            if (modes [m] != NOISE_SHAPING_DYNAMIC) {
                TASK_CHECK (adpcm_set_stereo_beam (t, 8, 3, 4) == 1);
                TASK_CHECK (adpcm_set_stereo_beam (t, 0, 0, 0) == 1);
            }

            TASK_CHECK (adpcm_encode_block_ex (t, toggled, &n2, pcm, 65, bps) == 1);
            TASK_CHECK (n1 == n2);
            TASK_CHECK (memcmp (plain, toggled, n1) == 0);

            adpcm_free_context (p);
            adpcm_free_context (t);
        }

    return 0;
}

/* ------------------------------- registration -------------------------------- */

const struct task_case task_cases[] = {
    { "search", "matches_production",     search_matches_production },
    { "search", "weighted_vs_independent",search_weighted_vs_independent },
    { "search", "asymmetric_channels",    search_asymmetric },
    { "search", "in_phase",               search_in_phase },
    { "search", "anti_phase",             search_anti_phase },
    { "search", "saturation",             search_saturation },
    { "search", "tie_lexicographic",      search_tie_lexicographic },
    { "search", "width_one",              search_width_one },
    { "search", "truncated_lookahead",    search_truncated_lookahead },

    { "bitstream", "decode_agrees",       bitstream_decode_agrees },
    { "bitstream", "standard_roundtrip",  bitstream_standard_roundtrip },

    { "history", "static_shaping",        history_static_shaping },
    { "history", "two_blocks",            history_two_blocks },
    { "history", "switch_toggle",         history_switch },
    { "history", "two_instances",         history_two_instances },
    { "history", "rejections_preserved",  history_rejections_preserved },
    { "history", "default_bytes_unchanged", history_default_bytes_unchanged },
};

const size_t task_case_count = sizeof (task_cases) / sizeof (task_cases [0]);
