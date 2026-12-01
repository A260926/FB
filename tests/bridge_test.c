/*
 * Tests for adpcm_encode_bridge().
 *
 * Three groups are registered with the shared task driver:
 *   optimal - global optimality, tie-breaking, state merging and exact SSE
 *   wire    - block header, nibble packing/padding and production decoder agreement
 *   failure - invalid arguments, state limits, no-path and retry behaviour
 *
 * The short-input checks compare against a self-contained exhaustive enumeration
 * (with its own copy of the IMA step logic) rather than against the library, so an
 * error in the production tables cannot hide behind a matching error in the test.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "task_support/check.h"
#include "adpcm-lib.h"

/* ------------------------- independent IMA 4-bit reference ------------------------- */

static const uint16_t ref_steps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
    34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
    724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
    3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

static const int ref_index_change[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static void ref_step (int32_t *pred, int *index, int nibble)
{
    int32_t step = ref_steps[*index], delta = step >> 3;

    if (nibble & 1) delta += step >> 2;
    if (nibble & 2) delta += step >> 1;
    if (nibble & 4) delta += step;

    if (nibble & 8) *pred -= delta;
    else *pred += delta;

    *index += ref_index_change[nibble & 7];
    if (*index < 0) *index = 0; else if (*index > 88) *index = 88;
    if (*pred < -32768) *pred = -32768; else if (*pred > 32767) *pred = 32767;
}

typedef struct {
    uint64_t sse;
    int found;
    uint8_t codes[32];
    uint64_t minimum_at_end;      /* smallest single-step error reaching the endpoint */
} ref_optimum;

/* Exhaustively evaluate every codeword sequence of length codes and retain the
 * minimum SSE, breaking ties by the lexicographically smallest code sequence. */

static void ref_exhaustive (const int16_t *pcm, int frames, int initial_index,
    int final_predictor, int final_index, ref_optimum *out)
{
    int codes = frames - 1, i;
    uint32_t total = 1;
    uint8_t code[32];

    for (i = 0; i < codes; i++) total *= 16;

    out->found = 0;
    out->sse = ~(uint64_t) 0;
    out->minimum_at_end = ~(uint64_t) 0;

    for (uint32_t v = 0; v < total; v++) {
        int32_t pred = pcm[0], err;
        int index = initial_index, k;
        uint64_t sse = 0;

        for (k = 0; k < codes; k++) {
            code[k] = (v >> (4 * k)) & 0xf;
            ref_step (&pred, &index, code[k]);
            err = pred - pcm[k + 1];
            sse += (uint64_t) ((int64_t) err * err);
        }

        if (pred != final_predictor || index != final_index)
            continue;

        out->found = 1;
        if (sse < out->sse ||
            (sse == out->sse && memcmp (code, out->codes, codes) < 0)) {
            out->sse = sse;
            memcpy (out->codes, code, codes);
        }
    }
}

/* Greedy local search: at every step pick the nibble whose reconstructed sample is
 * closest to the target sample (ties to the smaller nibble). */

static void ref_greedy (const int16_t *pcm, int frames, int initial_index,
    int32_t *end_pred, int *end_index)
{
    int codes = frames - 1, k, n;
    int32_t pred = pcm[0];
    int index = initial_index;

    for (k = 0; k < codes; k++) {
        uint64_t best = ~(uint64_t) 0;
        int best_nibble = 0;

        for (n = 0; n < 16; n++) {
            int32_t q = pred;
            int j = index, err;

            ref_step (&q, &j, n);
            err = q - pcm[k + 1];

            if ((uint64_t) ((int64_t) err * err) < best) {
                best = (uint64_t) ((int64_t) err * err);
                best_nibble = n;
            }
        }

        ref_step (&pred, &index, best_nibble);
    }

    *end_pred = pred;
    *end_index = index;
}

/* Independent decoder using the reference tables, so wire checks do not lean on
 * adpcm_decode_block(). */

static int ref_decode (int16_t *pcm, const uint8_t *block, size_t size)
{
    int32_t pred;
    int index, chunks, c, i;

    if (size < 4)
        return 0;

    pred = (int16_t) (block[0] | (block[1] << 8));
    index = block[2];
    pcm[0] = (int16_t) pred;

    if (index < 0 || index > 88 || block[3])
        return 0;

    chunks = (int) ((size - 4) / 4);

    for (c = 0; c < chunks; c++) {
        for (i = 0; i < 8; i++) {
            int nibble = (block[4 + c * 4 + i / 2] >> (4 * (i & 1))) & 0xf;

            ref_step (&pred, &index, nibble);
            pcm[1 + c * 8 + i] = (int16_t) pred;
        }
    }

    return 1 + chunks * 8;
}

/* Compute SSE of the reference decode over the real samples only (no padding). */

static uint64_t ref_sse (const int16_t *orig, const int16_t *decoded, int frames)
{
    uint64_t sse = 0;
    int i;

    for (i = 1; i < frames; i++) {
        int64_t e = (int64_t) orig[i] - decoded[i];
        sse += (uint64_t) (e * e);
    }

    return sse;
}

/* Validated by the production decoder and by the independent one; returns 0 on
 * success so callers can propagate the shared check protocol. */

static int check_roundtrip (const int16_t *pcm, int frames, int initial_index,
    int final_predictor, int final_index, const uint8_t *block, adpcm_bridge_result *result)
{
    int16_t decoded[34];
    int count, i;
    int prod_count;
    int16_t prod[34];

    count = ref_decode (decoded, block, result->bytes);
    TASK_CHECK (count > 0);
    TASK_CHECK (decoded[0] == pcm[0]);
    TASK_CHECK (decoded[frames - 1] == final_predictor);
    TASK_CHECK (ref_sse (pcm, decoded, frames) == result->sse);

    prod_count = adpcm_decode_block (prod, block, result->bytes, 1);
    TASK_CHECK (prod_count == count);

    for (i = 0; i < frames; i++)
        TASK_CHECK (prod[i] == decoded[i]);

    (void) initial_index;
    (void) final_index;

    return 0;
}

/* ------------------------------- optimal cases ------------------------------- */

static int case_optimal_short (void)
{
    static const struct {
        int16_t pcm[6];
        int frames, initial_index;
        int final_predictor, final_index;
    } vectors[] = {
        { { 33, 23, 5, 36, 0, 0 }, 4, 0, 25, 0 },           /* two-way tie at the end */
        { { 100, -500, 0, 0, 0, 0 }, 2, 5, 101, 4 },        /* single codeword */
        { { -50, -48, 0, 0, 0, 0 }, 2, 10, -48, 9 },       /* index steps down */
        { { 0, 11, -7, 23, -19, 37 }, 6, 0, -26, 9 },       /* five codewords */
        { { 100, -50, 400, -800, 900, 0 }, 5, 3, 131, 14 }, /* odd codeword count */
    };
    size_t vi;

    for (vi = 0; vi < sizeof (vectors) / sizeof (vectors[0]); vi++) {
        ref_optimum opt;
        adpcm_bridge_result result;
        uint8_t block[16];
        uint8_t codes[8];
        uint32_t total = 1;
        int status, k;

        ref_exhaustive (vectors[vi].pcm, vectors[vi].frames, vectors[vi].initial_index,
            vectors[vi].final_predictor, vectors[vi].final_index, &opt);
        TASK_CHECK (opt.found);

        memset (block, 0xcc, sizeof (block));
        status = adpcm_encode_bridge (block, sizeof (block), vectors[vi].pcm,
            vectors[vi].frames, vectors[vi].initial_index, vectors[vi].final_predictor,
            vectors[vi].final_index, 6000000, &result);

        if (status != ADPCM_BRIDGE_OK) {
            TASK_CHECK (!"vector unreachable");
            return 1;
        }

        TASK_CHECK (result.sse == opt.sse);

        for (k = 0; k < vectors[vi].frames - 1; k++)
            codes[k] = (block[4 + k / 2] >> (4 * (k & 1))) & 0xf;
        TASK_CHECK (memcmp (codes, opt.codes, vectors[vi].frames - 1) == 0);

        // confirm the enumeration was large enough to be a real search

        for (k = 0; k < vectors[vi].frames - 1; k++)
            total *= 16;
        TASK_CHECK (total >= 16);

        TASK_CHECK (check_roundtrip (vectors[vi].pcm, vectors[vi].frames, vectors[vi].initial_index,
            vectors[vi].final_predictor, vectors[vi].final_index, block, &result) == 0);
    }

    return 0;
}

static int case_optimal_tie (void)
{
    int16_t pcm[4] = { 33, 23, 5, 36 };
    const int optimum_sse = 557;
    uint8_t block[8];
    adpcm_bridge_result result;
    uint32_t v;
    int status, ties = 0;

    memset (block, 0xcc, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 4, 0, 25, 0, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.sse == (uint64_t) optimum_sse);

    // count all sequences reaching (25, 0) with the winning cost

    for (v = 0; v < 4096; v++) {
        int32_t pred = pcm[0];
        int index = 0, k;
        uint64_t sse = 0;

        for (k = 0; k < 3; k++) {
            int64_t e;
            ref_step (&pred, &index, (v >> (4 * k)) & 0xf);
            e = pred - pcm[k + 1];
            sse += (uint64_t) (e * e);
        }

        if (pred == 25 && index == 0 && sse == (uint64_t) optimum_sse)
            ties++;
    }

    TASK_CHECK (ties >= 2);

    // the winning sequence must be the lexicographically smallest of the tied ones

    {
        uint8_t chosen[3];
        uint8_t smallest[3] = { 15, 15, 15 };
        int first = 1;

        chosen[0] = (block[4] >> 0) & 15;
        chosen[1] = (block[4] >> 4) & 15;
        chosen[2] = (block[5] >> 0) & 15;

        for (v = 0; v < 4096; v++) {
            int32_t pred = pcm[0];
            int index = 0, k;
            uint64_t sse = 0;
            uint8_t cand[3];

            for (k = 0; k < 3; k++) {
                int64_t e;
                cand[k] = (v >> (4 * k)) & 0xf;
                ref_step (&pred, &index, cand[k]);
                e = pred - pcm[k + 1];
                sse += (uint64_t) (e * e);
            }

            if (pred == 25 && index == 0 && sse == (uint64_t) optimum_sse &&
                (first || memcmp (cand, smallest, 3) < 0)) {
                memcpy (smallest, cand, 3);
                first = 0;
            }
        }

        TASK_CHECK (memcmp (chosen, smallest, 3) == 0);
    }

    return 0;
}

/* A greedy/local optimum that is cheaper early cannot reach the endpoint, so the
 * whole sequence has to be solved rather than accepted one sample at a time. */

static int case_optimal_beats_greedy (void)
{
    int16_t pcm[4] = { -200, -130, -170, -191 };
    adpcm_bridge_result result;
    uint8_t block[16];
    int32_t end_pred;
    int end_index, status;
    ref_optimum opt;

    ref_greedy (pcm, 4, 0, &end_pred, &end_index);
    TASK_CHECK (end_pred != -200 || end_index != 0);

    memset (block, 0xcc, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 4, 0, -200, 0, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);

    ref_exhaustive (pcm, 4, 0, -200, 0, &opt);
    TASK_CHECK (opt.found);
    TASK_CHECK (result.sse == opt.sse);

    TASK_CHECK (check_roundtrip (pcm, 4, 0, -200, 0, block, &result) == 0);

    return 0;
}

/* Longer reachable input: state merging must preserve the exact global optimum.
 * Seven codewords still fit an independent exhaustive enumeration. */

static int case_optimal_merge (void)
{
    int16_t pcm[7] = { 0, 120, -40, 300, -210, 90, -30 };
    uint8_t block[16];
    adpcm_bridge_result result;
    int status;
    ref_optimum opt;

    status = adpcm_encode_bridge (block, sizeof (block), pcm, 7, 6, 56, 17, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.bytes == 8);

    ref_exhaustive (pcm, 7, 6, 56, 17, &opt);
    TASK_CHECK (opt.found);
    TASK_CHECK (result.sse == opt.sse);

    {
        uint8_t codes[8];
        int k;

        for (k = 0; k < 6; k++)
            codes[k] = (block[4 + k / 2] >> (4 * (k & 1))) & 0xf;
        TASK_CHECK (memcmp (codes, opt.codes, 6) == 0);
    }

    TASK_CHECK (check_roundtrip (pcm, 7, 6, 56, 17, block, &result) == 0);

    return 0;
}

/* Independent full-state Viterbi using the reference step (cost only; path equality
 * is already covered by the exhaustive short cases). This exercises merging on an
 * input long enough that 16^(frames-1) enumeration is impossible. */

static uint64_t ref_viterbi_cost (const int16_t *pcm, int frames, int initial_index,
    int final_predictor, int final_index, int *found)
{
    enum { KEY_COUNT = 65536 * 89 };
    uint32_t *cur = malloc (sizeof (uint32_t) * 700000);
    uint32_t *nxt = malloc (sizeof (uint32_t) * 700000);
    uint64_t *layer_costs = malloc (sizeof (uint64_t) * 700000);
    uint64_t *layer_costs_next = malloc (sizeof (uint64_t) * 700000);
    uint64_t *best = malloc (sizeof (uint64_t) * KEY_COUNT);
    uint64_t answer = ~(uint64_t) 0;
    size_t count = 1, ncount, i;
    uint32_t start_key;
    int layer, nibble, ok = 1;

    if (!cur || !nxt || !layer_costs || !layer_costs_next || !best) {
        free (cur); free (nxt); free (layer_costs); free (layer_costs_next); free (best);
        *found = 0;
        return 0;
    }

    memset (best, 0xff, sizeof (uint64_t) * KEY_COUNT);

    start_key = (uint32_t) (((int32_t) pcm[0] + 32768) * 89 + initial_index);
    cur[0] = start_key;
    layer_costs[0] = 0;
    best[start_key] = 0;
    *found = 0;

    for (layer = 1; layer <= frames - 1 && ok; layer++) {
        ncount = 0;

        // clear the previous layer's cost slots first so a successor that coincides
        // with an older state is treated as new for this layer

        for (i = 0; i < count; i++)
            best[cur[i]] = ~(uint64_t) 0;

        for (i = 0; i < count; i++) {
            int32_t pred = (int32_t) (cur[i] / 89) - 32768;
            int index = (int) (cur[i] % 89);
            uint64_t base = layer_costs[i];

            for (nibble = 0; nibble < 16; nibble++) {
                int32_t np = pred;
                int ni = index;
                uint32_t key;
                uint64_t cost;
                int64_t err;

                ref_step (&np, &ni, nibble);
                key = (uint32_t) ((np + 32768) * 89 + ni);
                err = (int64_t) np - pcm[layer];
                cost = base + (uint64_t) (err * err);

                if (best[key] == ~(uint64_t) 0) {
                    if (ncount >= 700000) { ok = 0; break; }
                    nxt[ncount] = key;
                    layer_costs_next[ncount] = cost;
                    best[key] = cost;
                    ncount++;
                }
                else if (cost < best[key]) {
                    size_t pos;

                    best[key] = cost;
                    for (pos = 0; pos < ncount; pos++)
                        if (nxt[pos] == key) { layer_costs_next[pos] = cost; break; }
                }
            }

            if (!ok) break;
        }

        {
            uint32_t *swap = cur; cur = nxt; nxt = swap;
            uint64_t *swapc = layer_costs; layer_costs = layer_costs_next; layer_costs_next = swapc;
        }

        count = ncount;

        if (!count)
            ok = 0;
    }

    if (ok) {
        uint32_t target_key = (uint32_t) (((int32_t) final_predictor + 32768) * 89 + final_index);

        if (best[target_key] != ~(uint64_t) 0) {
            answer = best[target_key];
            *found = 1;
        }
    }

    free (cur); free (nxt); free (layer_costs); free (layer_costs_next); free (best);
    return answer;
}

static int case_optimal_merge_medium (void)
{
    int16_t pcm[9];
    int32_t pred;
    int index, i, status, found;
    uint8_t block[4 + 4 * 4];
    adpcm_bridge_result result;

    for (i = 0; i < 9; i++)
        pcm[i] = (int16_t) (((i * 733) % 4001) - 2000);

    pred = pcm[0];
    index = 12;

    for (i = 0; i < 8; i++)
        ref_step (&pred, &index, (i * 5 + 3) & 15);

    memset (block, 0xcc, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 9, 12, (int16_t) pred, index, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);

    {
        uint64_t refcost = ref_viterbi_cost (pcm, 9, 12, pred, index, &found);

        TASK_CHECK (found);
        TASK_CHECK (result.sse == refcost);
    }

    return 0;
}

/* Saturated reconstructions still clamp and still count with exact uint64 SSE. */

static int case_optimal_saturation (void)
{
    int16_t pcm[2] = { 32000, 32767 };
    adpcm_bridge_result result;
    uint8_t block[8];
    int status;

    memset (block, 0xcc, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 2, 88, 32767, 88, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.sse == 0);
    TASK_CHECK (block[0] == (uint8_t) (32000 & 0xff));
    TASK_CHECK (block[1] == (uint8_t) (32000 >> 8));

    {
        int16_t decoded[8];
        int count = ref_decode (decoded, block, result.bytes);

        TASK_CHECK (count == 9);
        TASK_CHECK (decoded[1] == 32767);
        TASK_CHECK (ref_sse (pcm, decoded, 2) == 0);
    }

    // negative saturation

    pcm[0] = -32000;
    pcm[1] = -32768;

    memset (block, 0xcc, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 2, 88, -32768, 88, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.sse == 0);

    {
        int16_t decoded[8];
        int count = ref_decode (decoded, block, result.bytes);

        TASK_CHECK (count == 9);
        TASK_CHECK (decoded[1] == -32768);
        TASK_CHECK (ref_sse (pcm, decoded, 2) == 0);
    }

    return 0;
}

static int case_optimal_index_extremes (void)
{
    // index ends at 88 (nibble 7 from index 80 adds +8)
    {
        int16_t pcm[2] = { 5000, 32767 };
        adpcm_bridge_result result;
        uint8_t block[8];
        int status;

        memset (block, 0xcc, sizeof (block));
        status = adpcm_encode_bridge (block, sizeof (block), pcm, 2, 80, 32767, 88, 6000000, &result);
        TASK_CHECK (status == ADPCM_BRIDGE_OK);
        TASK_CHECK (result.bytes == 8);
    }

    // index ends at 0 (nibble 0 from index 1 subtracts 1)
    {
        int16_t pcm[2] = { -3000, -2999 };
        adpcm_bridge_result result;
        uint8_t block[8];
        int status;

        memset (block, 0xcc, sizeof (block));
        status = adpcm_encode_bridge (block, sizeof (block), pcm, 2, 1, -2999, 0, 6000000, &result);
        TASK_CHECK (status == ADPCM_BRIDGE_OK);
        TASK_CHECK (result.bytes == 8);
    }

    // index clamped at 88 stays at 88 when a saturating codeword is chosen

    {
        int16_t pcm[2] = { 0, 32767 };
        adpcm_bridge_result result;
        uint8_t block[8];
        int status;

        memset (block, 0xcc, sizeof (block));
        status = adpcm_encode_bridge (block, sizeof (block), pcm, 2, 88, 32767, 88, 6000000, &result);
        TASK_CHECK (status == ADPCM_BRIDGE_OK);
        TASK_CHECK (result.bytes == 8);
        TASK_CHECK (result.sse == 0);
    }

    return 0;
}

/* frames spans the whole accepted range; 33 frames is the largest. */

static int case_optimal_frame_bounds (void)
{
    int16_t pcm[33];
    int32_t pred;
    int index = 8, i, status;
    uint8_t block[4 + 4 * 4];
    adpcm_bridge_result result;

    for (i = 0; i < 33; i++)
        pcm[i] = (int16_t) (((i * 1709) % 9001) - 4500);

    pred = pcm[0];
    index = 8;

    for (i = 0; i < 32; i++)
        ref_step (&pred, &index, (i * 3 + 1) & 15);

    memset (block, 0xcc, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 33, 8, (int16_t) pred, index, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.bytes == 4 + 4 * 4);

    // frames == 9 has eight codewords, exactly filling one 4-byte chunk

    {
        int16_t pcm9[9];
        uint8_t block9[8];
        int32_t p = 0;
        int j = 5, k;

        for (k = 0; k < 9; k++)
            pcm9[k] = (int16_t) (k * 37 - 90);

        p = pcm9[0];
        for (k = 0; k < 8; k++)
            ref_step (&p, &j, (k * 5) & 15);

        memset (block9, 0xcc, sizeof (block9));
        status = adpcm_encode_bridge (block9, sizeof (block9), pcm9, 9, 5, (int16_t) p, j, 6000000, &result);
        TASK_CHECK (status == ADPCM_BRIDGE_OK);
        TASK_CHECK (result.bytes == 8);
    }

    return 0;
}

/* -------------------------------- wire cases -------------------------------- */

static int case_wire_header_and_padding (void)
{
    int16_t pcm[5] = { -1234, 600, -900, 1300, -200 };
    uint8_t block[16];
    adpcm_bridge_result result;
    int status, i;

    memset (block, 0xa5, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 5, 6, -1193, 17, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.bytes == 8);

    TASK_CHECK (block[0] == (uint8_t) ((uint16_t) (-1234) & 0xff));
    TASK_CHECK (block[1] == (uint8_t) (((uint16_t) (-1234) >> 8) & 0xff));
    TASK_CHECK (block[2] == 6);
    TASK_CHECK (block[3] == 0);

    // bytes beyond the declared block must be untouched

    for (i = 8; i < 16; i++)
        TASK_CHECK (block[i] == 0xa5);

    // padding nibbles in the final chunk are zero

    TASK_CHECK (block[6] == 0 && block[7] == 0);

    TASK_CHECK (check_roundtrip (pcm, 5, 6, -1193, 17, block, &result) == 0);

    return 0;
}

static int case_wire_padding_zero (void)
{
    int16_t pcm[4] = { 0, 40, -20, 60 };
    uint8_t block[8];
    adpcm_bridge_result result;
    int status;

    memset (block, 0x5a, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 4, 0, 14, 6, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.bytes == 8);

    // three real codewords leave the high nibble of byte 5 as zero padding

    TASK_CHECK ((block[5] & 0xf0) == 0);
    TASK_CHECK (block[6] == 0 && block[7] == 0);

    TASK_CHECK (check_roundtrip (pcm, 4, 0, 14, 6, block, &result) == 0);

    return 0;
}

/* Both the reference decoder and the production decoder must agree for odd and even
 * codeword counts, and padding must decode without affecting the real samples. */

static int case_wire_odd_and_even (void)
{
    static const int frame_counts[] = { 3, 4, 6, 7, 9, 10 };
    size_t fi;

    for (fi = 0; fi < sizeof (frame_counts) / sizeof (frame_counts[0]); fi++) {
        int frames = frame_counts [fi], codes = frames - 1, i;
        int16_t pcm[16];
        uint8_t block[4 + 4 * 4];
        adpcm_bridge_result result;
        int16_t decoded[32], prod[32];
        int32_t pred;
        int index = 4, status, count, prod_count;

        for (i = 0; i < frames; i++)
            pcm[i] = (int16_t) (((i * 2789) % 7001) - 3500);

        pred = pcm[0];
        index = 4;

        for (i = 0; i < codes; i++)
            ref_step (&pred, &index, (i * 7 + 2) & 15);

        memset (block, 0xa5, sizeof (block));
        status = adpcm_encode_bridge (block, sizeof (block), pcm, frames, 4,
            (int16_t) pred, index, 6000000, &result);
        TASK_CHECK (status == ADPCM_BRIDGE_OK);
        TASK_CHECK (result.bytes == 4 + (size_t) 4 * ((codes + 7) / 8));

        count = ref_decode (decoded, block, result.bytes);
        TASK_CHECK (count == 1 + (int) ((result.bytes - 4) / 4) * 8);
        TASK_CHECK (decoded[frames - 1] == pred);
        TASK_CHECK (ref_sse (pcm, decoded, frames) == result.sse);

        prod_count = adpcm_decode_block (prod, block, result.bytes, 1);
        TASK_CHECK (prod_count == count);

        for (i = 0; i < frames; i++)
            TASK_CHECK (prod[i] == decoded[i]);
    }

    return 0;
}

/* Nibble order: the first codeword is the low nibble of the first data byte. */

static int case_wire_nibble_order (void)
{
    // single codeword from index 0 with pcm[0] = 0: nibble 7 adds 11 and leaves the
    // predictor at 11 and index at 8, so it must be the low nibble of byte 4

    int16_t pcm[2] = { 0, 11 };
    uint8_t block[8];
    adpcm_bridge_result result;
    int status;

    memset (block, 0xcc, sizeof (block));
    status = adpcm_encode_bridge (block, sizeof (block), pcm, 2, 0, 11, 8, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.sse == 0);
    TASK_CHECK (block[4] == 0x07);      // nibble 7 in the low half, high half padding 0
    TASK_CHECK (block[5] == 0 && block[6] == 0 && block[7] == 0);

    return 0;
}

/* -------------------------------- failure cases -------------------------------- */

static int case_failure_invalid_arguments (void)
{
    int16_t pcm[2] = { 0, 11 };
    uint8_t out[8];
    adpcm_bridge_result result;
    int status;

    memset (out, 0x5a, sizeof (out));
    result.bytes = 77;
    result.sse = 88;

    #define EXPECT_INVALID(call) do { \
        status = (call); \
        TASK_CHECK (status == ADPCM_BRIDGE_INVALID); \
        TASK_CHECK (out[0] == 0x5a && out[7] == 0x5a); \
        TASK_CHECK (result.bytes == 77 && result.sse == 88); \
    } while (0)

    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), pcm, 1, 0, 11, 8, 6000000, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), pcm, 34, 0, 11, 8, 6000000, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), pcm, 2, -1, 11, 8, 6000000, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), pcm, 2, 89, 11, 8, 6000000, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 11, 89, 6000000, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 11, 8, 0, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 11, 8, 6000001, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, 7, pcm, 2, 0, 11, 8, 6000000, &result));
    EXPECT_INVALID (adpcm_encode_bridge (NULL, sizeof (out), pcm, 2, 0, 11, 8, 6000000, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), NULL, 2, 0, 11, 8, 6000000, &result));
    EXPECT_INVALID (adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 11, 8, 6000000, NULL));

    #undef EXPECT_INVALID

    status = adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 11, 8, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.bytes == 8);

    return 0;
}

/* A limit below layer 1's true distinct-state count is LIMIT (not NO_PATH), and the
 * first limit that fits completes. */

static int case_failure_limit (void)
{
    int16_t pcm[2] = { 0, 11 };
    uint8_t out[8];
    adpcm_bridge_result result;
    int limit, k, status;

    for (limit = 1; limit <= 14; limit++) {
        memset (out, 0xcc, sizeof (out));
        result.bytes = 91;
        result.sse = 92;

        status = adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 11, 8, (uint32_t) limit, &result);
        TASK_CHECK (status == ADPCM_BRIDGE_LIMIT);
        TASK_CHECK (result.bytes == 91 && result.sse == 92);

        for (k = 0; k < (int) sizeof (out); k++)
            TASK_CHECK (out[k] == 0xcc);
    }

    status = adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 11, 8, 15, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.bytes == 8);
    TASK_CHECK (result.sse == 0);

    return 0;
}

/* A genuinely unreachable endpoint returns NO_PATH without touching out/result. */

static int case_failure_no_path (void)
{
    int16_t pcm[2] = { 0, 0 };
    uint8_t out[8];
    adpcm_bridge_result result;
    int status;

    memset (out, 0x33, sizeof (out));
    result.bytes = 5;
    result.sse = 6;

    status = adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 0, 5, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_NO_PATH);
    TASK_CHECK (out[0] == 0x33 && out[7] == 0x33);
    TASK_CHECK (result.bytes == 5 && result.sse == 6);

    {
        int16_t p2[2] = { 0, 0 };

        memset (out, 0x33, sizeof (out));
        result.bytes = 7;
        result.sse = 8;
        status = adpcm_encode_bridge (out, sizeof (out), p2, 2, 88, 0, 0, 6000000, &result);
        TASK_CHECK (status == ADPCM_BRIDGE_NO_PATH);
        TASK_CHECK (result.bytes == 7 && result.sse == 8);
    }

    // unrelated reachable call still succeeds afterwards on the same buffers

    pcm[1] = 11;
    status = adpcm_encode_bridge (out, sizeof (out), pcm, 2, 0, 11, 8, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.bytes == 8);

    return 0;
}

/* Failure then success on the same buffers proves the "leave untouched" contract for
 * LIMIT and NO_PATH. */

static int case_failure_retry (void)
{
    int16_t pcm[4] = { 100, -50, 400, -800 };
    uint8_t out[8];
    adpcm_bridge_result result;
    int status, k;

    memset (out, 0xcc, sizeof (out));
    result.bytes = 0;
    result.sse = 0;

    status = adpcm_encode_bridge (out, sizeof (out), pcm, 4, 3, 113, 15, 4, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_LIMIT);
    for (k = 0; k < (int) sizeof (out); k++)
        TASK_CHECK (out[k] == 0xcc);
    TASK_CHECK (result.bytes == 0 && result.sse == 0);

    status = adpcm_encode_bridge (out, sizeof (out), pcm, 4, 3, 113, 15, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);
    TASK_CHECK (result.bytes == 8);

    pcm[1] = pcm[2] = pcm[3] = 0;
    memset (out, 0xcc, sizeof (out));
    result.bytes = 0;
    result.sse = 0;
    status = adpcm_encode_bridge (out, sizeof (out), pcm, 4, 3, -30000, 0, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_NO_PATH);
    TASK_CHECK (out[0] == 0xcc && result.bytes == 0);

    // the same arguments with a reachable endpoint succeed after a rebuild

    status = adpcm_encode_bridge (out, sizeof (out), pcm, 2, 3, 101, 2, 6000000, &result);
    TASK_CHECK (status == ADPCM_BRIDGE_OK);

    return 0;
}

/* ---------------------------------------------------------------- registration - */

const struct task_case task_cases[] = {
    { "optimal", "short_exhaustive", case_optimal_short },
    { "optimal", "tie_lexicographic", case_optimal_tie },
    { "optimal", "beats_greedy", case_optimal_beats_greedy },
    { "optimal", "merge_seven", case_optimal_merge },
    { "optimal", "merge_medium", case_optimal_merge_medium },
    { "optimal", "saturation", case_optimal_saturation },
    { "optimal", "index_extremes", case_optimal_index_extremes },
    { "optimal", "frame_bounds", case_optimal_frame_bounds },
    { "wire", "header_and_padding", case_wire_header_and_padding },
    { "wire", "padding_zero", case_wire_padding_zero },
    { "wire", "odd_and_even", case_wire_odd_and_even },
    { "wire", "nibble_order", case_wire_nibble_order },
    { "failure", "invalid_arguments", case_failure_invalid_arguments },
    { "failure", "limit", case_failure_limit },
    { "failure", "no_path", case_failure_no_path },
    { "failure", "retry", case_failure_retry },
};

const size_t task_case_count = sizeof (task_cases) / sizeof (task_cases[0]);
