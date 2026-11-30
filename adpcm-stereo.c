////////////////////////////////////////////////////////////////////////////
//                           **** ADPCM-XQ ****                           //
//                  Xtreme Quality ADPCM Encoder/Decoder                  //
//                    Copyright (c) 2024 David Bryant.                    //
//                          All Rights Reserved.                          //
//      Distributed under the BSD Software License (see license.txt)      //
////////////////////////////////////////////////////////////////////////////

// Optional joint stereo beam search for standard 4-bit IMA-ADPCM.
//
// For every output frame the search starts from the committed left/right
// encoder states and expands, at each lookahead layer, all 256 possible
// (left nibble << 4 | right nibble) pairs. Every candidate is reconstructed
// with the exact production IMA step/index/saturation logic and the exact
// static noise-shaping update (adpcm_ima_apply_4bit in adpcm-lib-internal.h),
// so trial paths and committed samples share one code path.
//
// The first layer fans the single committed state out to all 256 pairs and
// keeps every one of them: there is nothing to prune until distinct multi-step
// paths compete. From the second layer onward each retained path is again
// expanded by 256 pairs and only the globally best "width" paths survive,
// folded in incrementally (so the whole 256*256 expansion is never materialized
// at once). Ordering is accumulated cost then lexicographic pair sequence.
//
// Per-frame pair cost:
//
//      (eL + eR)^2 + side_weight * (eL - eR)^2
//
// where eL/eR are the reconstruction errors against the (possibly shaped)
// targets. Only the first pair of the winning path is committed; the next
// frame is searched again from the real new state. The output is plain 4-bit
// IMA, so stock decoders need no changes.

#include <stdlib.h>
#include <string.h>

#include "adpcm-lib-internal.h"
#include "adpcm-stereo.h"

#define STEREO_BEAM_MAX_WIDTH   64
#define STEREO_BEAM_MAX_DEPTH   8
#define STEREO_BEAM_PAIRS       256     // 16 left nibbles * 16 right nibbles
#define STEREO_BEAM_FRONT       STEREO_BEAM_PAIRS   // full first fan-out is retained

// One surviving (or generated) search path. The channel states are private to
// the trial; the committed context is never modified while expanding.
struct beam_node {
    struct adpcm_channel chan [2];                  // trial L/R state
    uint64_t cost;                                  // accumulated pair cost
    uint8_t path [STEREO_BEAM_MAX_DEPTH];           // pair sequence, (left<<4)|right
    int plen;                                       // number of valid pairs in path
};

struct beam_state {
    int width, depth, side_weight;
    struct beam_node *ring [2];                     // two alternating beam layers
};

static void stereo_beam_encode (struct adpcm_context *pcnxt, uint8_t *outbuf, size_t *outbufsize,
    const int16_t *inbuf, int inbufcount);

// Order by accumulated cost, breaking ties on the full pair sequence compared
// lexicographically (each pair is already (left<<4)|right). Equal sequences
// compare equal and are both retained: identical states are never merged.

static int beam_node_cmp (const void *pa, const void *pb)
{
    const struct beam_node *a = (const struct beam_node *) pa;
    const struct beam_node *b = (const struct beam_node *) pb;
    int k;

    if (a->cost < b->cost) return -1;
    if (a->cost > b->cost) return 1;

    for (k = 0; k < a->plen; ++k) {
        if (a->path [k] < b->path [k]) return -1;
        if (a->path [k] > b->path [k]) return 1;
    }

    return 0;
}

// Insert node into the sorted (best first) dst[0..count-1], never holding more
// than cap entries. Returns the new count. This is the bounded-memory equivalent
// of sorting the entire expansion and keeping the best cap paths.

static int beam_insert (struct beam_node *dst, int count, int cap, const struct beam_node *node)
{
    int pos;

    if (count < cap)
        pos = count;
    else if (beam_node_cmp (node, &dst [cap - 1]) >= 0)
        return count;                       // not better than the current worst
    else
        pos = cap - 1;

    while (pos > 0 && beam_node_cmp (node, &dst [pos - 1]) < 0) {
        dst [pos] = dst [pos - 1];
        pos--;
    }

    dst [pos] = *node;
    return count < cap ? count + 1 : cap;
}

static void beam_free (struct beam_state *beam)
{
    if (!beam)
        return;

    free (beam->ring [0]);
    free (beam->ring [1]);
    free (beam);
}

// release hook with the generic signature stored in the encoder context
static void beam_release (void *beam)
{
    beam_free ((struct beam_state *) beam);
}

static struct beam_state *beam_create (int width, int depth, int side_weight)
{
    struct beam_state *beam = malloc (sizeof (struct beam_state));

    if (!beam)
        return NULL;

    beam->width = width;
    beam->depth = depth;
    beam->side_weight = side_weight;

    // each layer must be able to hold the full retained first fan-out (256)
    beam->ring [0] = malloc (sizeof (struct beam_node) * STEREO_BEAM_FRONT);
    beam->ring [1] = malloc (sizeof (struct beam_node) * STEREO_BEAM_FRONT);

    if (!beam->ring [0] || !beam->ring [1]) {
        beam_free (beam);
        return NULL;
    }

    return beam;
}

int adpcm_set_stereo_beam (void *ctx, unsigned width, unsigned depth, unsigned side_weight)
{
    struct adpcm_context *pcnxt = (struct adpcm_context *) ctx;
    struct beam_state *beam;

    // only stereo contexts are eligible, and only with shaping off or static
    // (dynamic shaping has no per-trial shaping weights to follow)

    if (!pcnxt || pcnxt->num_channels != 2)
        return 0;

    if (pcnxt->config_flags & NOISE_SHAPING_DYNAMIC)
        return 0;

    // all zeroes disables the feature and restores the stock encoder

    if (width == 0 && depth == 0 && side_weight == 0) {
        beam_free ((struct beam_state *) pcnxt->beam);
        pcnxt->beam = NULL;
        pcnxt->beam_encode = NULL;
        pcnxt->beam_release = NULL;
        return 1;
    }

    // any other request must have all three parameters in range; on failure
    // the existing configuration (including "off") is left untouched

    if (width < 1 || width > STEREO_BEAM_MAX_WIDTH ||
        depth < 1 || depth > STEREO_BEAM_MAX_DEPTH ||
        side_weight < 1 || side_weight > 8)
        return 0;

    beam = beam_create ((int) width, (int) depth, (int) side_weight);

    if (!beam)
        return 0;

    beam_free ((struct beam_state *) pcnxt->beam);
    pcnxt->beam = beam;
    pcnxt->beam_encode = stereo_beam_encode;
    pcnxt->beam_release = beam_release;
    return 1;
}

// Encode one block's worth of post-header stereo frames (inbufcount frames,
// interleaved L/R) into the 4-bit interleaved chunk layout. The block header
// and the initial step indices have already been handled by the caller.

static void stereo_beam_encode (struct adpcm_context *pcnxt, uint8_t *outbuf, size_t *outbufsize,
    const int16_t *inbuf, int inbufcount)
{
    struct beam_state *beam = (struct beam_state *) pcnxt->beam;
    int shaping_enabled = (pcnxt->config_flags & NOISE_SHAPING_ENABLED) != 0;
    int ring_count [2];
    int shiftbits [2] = { 0, 0 }, numbits [2] = { 0, 0 }, bytepos [2] = { 0, 0 };
    int ch, i;

    // mirror the per-channel shaping weight setup done by the stock chunk coder

    for (ch = 0; ch < 2; ++ch)
        pcnxt->channels [ch].shaping_weight = shaping_enabled ? pcnxt->static_shaping_weight : 0;

    for (i = 0; i < inbufcount; ++i) {
        int horizon = beam->depth;
        int layer, s, p;

        // shorten the lookahead at the block tail; no frame past the block is
        // ever read and no future PCM is synthesized

        if (horizon > inbufcount - i)
            horizon = inbufcount - i;

        // seed the beam with the single committed state

        beam->ring [0] [0].chan [0] = pcnxt->channels [0];
        beam->ring [0] [0].chan [1] = pcnxt->channels [1];
        beam->ring [0] [0].cost = 0;
        beam->ring [0] [0].plen = 0;
        ring_count [0] = 1;

        for (layer = 0; layer < horizon; ++layer) {
            int src_idx = layer & 1;
            int dst_idx = (layer + 1) & 1;
            int count = 0;

            // The first layer expands one committed state into all 256 pairs and
            // retains the complete front (no pruning). Later layers fold every
            // expansion straight into a width-bounded sorted layer, so the full
            // 256*256 set is never materialized and no per-node allocation occurs.

            int cap = (layer == 0) ? STEREO_BEAM_FRONT : beam->width;

            for (s = 0; s < ring_count [src_idx]; ++s) {
                for (p = 0; p < STEREO_BEAM_PAIRS; ++p) {
                    struct beam_node trial = beam->ring [src_idx] [s];
                    int32_t eL, eR;
                    int64_t sum, diff, step_cost;

                    eL = adpcm_ima_apply_4bit (&trial.chan [0], p >> 4,
                        inbuf [((i + layer) * 2)], shaping_enabled);
                    eR = adpcm_ima_apply_4bit (&trial.chan [1], p & 0x0f,
                        inbuf [((i + layer) * 2) + 1], shaping_enabled);

                    sum = (int64_t) eL + eR;
                    diff = (int64_t) eL - eR;
                    step_cost = sum * sum + (int64_t) beam->side_weight * diff * diff;

                    trial.cost += (uint64_t) step_cost;
                    trial.path [layer] = (uint8_t) p;
                    trial.plen = layer + 1;
                    count = beam_insert (beam->ring [dst_idx], count, cap, &trial);
                }
            }

            ring_count [dst_idx] = count;
        }

        // commit only the first pair of the best path, then re-search next
        // frame from the real, newly updated context, and pack it straight
        // into the standard per-channel 4-byte interleaved chunk layout

        {
            uint8_t best_pair = beam->ring [horizon & 1] [0].path [0];
            uint8_t nibble [2] = { (uint8_t) (best_pair >> 4), (uint8_t) (best_pair & 0x0f) };

            adpcm_ima_apply_4bit (&pcnxt->channels [0], nibble [0], inbuf [i * 2], shaping_enabled);
            adpcm_ima_apply_4bit (&pcnxt->channels [1], nibble [1], inbuf [i * 2 + 1], shaping_enabled);

            for (ch = 0; ch < 2; ++ch) {
                shiftbits [ch] |= nibble [ch] << numbits [ch];

                if ((numbits [ch] += 4) >= 8) {
                    outbuf [(bytepos [ch] & ~3) * 2 + (ch * 4) + (bytepos [ch] & 3)] =
                        (uint8_t) shiftbits [ch];
                    shiftbits [ch] >>= 8;
                    numbits [ch] -= 8;
                    bytepos [ch]++;
                }
            }
        }
    }

    // flush the final partial byte of each channel, if any

    for (ch = 0; ch < 2; ++ch)
        if (numbits [ch])
            outbuf [(bytepos [ch] & ~3) * 2 + (ch * 4) + (bytepos [ch] & 3)] =
                (uint8_t) shiftbits [ch];

    *outbufsize += (size_t) ((inbufcount * 4 + 31) / 32 * 2 * 4);
}
