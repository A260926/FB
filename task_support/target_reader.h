/*
 * target_reader.h - independent AAC-LC bitstream reader for the task3
 * verification suite.
 *
 * It is deliberately written from the AAC syntax (not reused from the
 * encoder's bit buffer / writer): a MSB-first bit reader walks the ADTS
 * header, the SCE(C) and CPE(L/R) elements, ICS info, MS info, section
 * data, scale-factor Huffman data (decoded through reverse trees built from
 * the standard ROM code tables), TNS, pulse/gain-control flags and the
 * Huffman spectral data (including sign bits and ESC escape sequences).
 * Decoded coefficients are compared against the encoder's read-only
 * observation snapshot, proving the walk really traversed the spectra.
 * Fill elements and the single ID_END + byte alignment are parsed too.
 */
#ifndef TASK_SUPPORT_TARGET_READER_H
#define TASK_SUPPORT_TARGET_READER_H

#include <stdint.h>
#include <string.h>
#include "typedef.h"
#include "aac_rom.h"
#include "task3_obs.h"

#define T3R_ID_SCE 0
#define T3R_ID_CPE 1
#define T3R_ID_FIL 6
#define T3R_ID_END 7

typedef struct {
    const unsigned char *base;
    size_t nbytes;
    unsigned bitpos;
    int err;
} T3BR;

static unsigned t3br_bits(T3BR *r, int n)
{
    unsigned v = 0;
    int i;
    if (n <= 0) return 0;
    for (i = 0; i < n; i++) {
        size_t byte = r->bitpos >> 3;
        unsigned bit = 7u - (r->bitpos & 7u);
        unsigned b;
        if (byte >= r->nbytes) { r->err = 1; return 0; }
        b = (r->base[byte] >> bit) & 1u;
        v = (v << 1) | b;
        r->bitpos++;
    }
    return v;
}

/* ---------------- Huffman reverse trees built from the ROM tables ------- */

typedef struct { int ch[2]; int sym; } T3HTNode;
#define T3R_HT_POOL 32768
static T3HTNode t3r_ht_pool[T3R_HT_POOL];
static int t3r_ht_nused;

typedef struct { int root; int maxlen; } T3HT;
static T3HT t3r_ht[13];   /* index 1..11 spectral books, 12 scalefactor */
static int t3r_reader_built;

static int t3r_ht_node(void)
{
    int i = t3r_ht_nused++;
    t3r_ht_pool[i].ch[0] = -1;
    t3r_ht_pool[i].ch[1] = -1;
    t3r_ht_pool[i].sym = -1;
    return i;
}

static void t3r_ht_insert(T3HT *ht, unsigned code, int len, int sym)
{
    int node = ht->root;
    int i;
    for (i = len - 1; i >= 0; i--) {
        int b = (int)((code >> i) & 1u);
        if (t3r_ht_pool[node].ch[b] < 0)
            t3r_ht_pool[node].ch[b] = t3r_ht_node();
        node = t3r_ht_pool[node].ch[b];
    }
    t3r_ht_pool[node].sym = sym;
    if (len > ht->maxlen) ht->maxlen = len;
}

static int t3r_ht_decode(T3BR *r, T3HT *ht)
{
    int node = ht->root;
    int guard = 0;
    for (;;) {
        int sym = t3r_ht_pool[node].sym;
        if (sym >= 0) return sym;
        if (guard++ > 64) { r->err = 1; return -1; }
        if (r->bitpos >= (unsigned)r->nbytes * 8u) { r->err = 1; return -1; }
        {
            int b = (int)t3br_bits(r, 1);
            if (r->err) return -1;
            node = t3r_ht_pool[node].ch[b];
            if (node < 0) { r->err = 1; return -1; }
        }
    }
}

static void t3r_build_trees(void)
{
    int a, b, c, d, i;
    if (t3r_reader_built) return;
    t3r_reader_built = 1;
    t3r_ht_nused = 0;
    for (i = 0; i < 13; i++) {
        t3r_ht[i].root = t3r_ht_node();
        t3r_ht[i].maxlen = 0;
    }
    /* books 1/2: signed quadruplets indexed by value+1 in {-1,0,1} */
    for (a = 0; a < 3; a++) for (b = 0; b < 3; b++)
      for (c = 0; c < 3; c++) for (d = 0; d < 3; d++) {
        int sym = ((a * 3 + b) * 3 + c) * 3 + d;
        t3r_ht_insert(&t3r_ht[1], huff_ctab1[a][b][c][d],
                      huff_ltab1_2[a][b][c][d] >> 8, sym);
        t3r_ht_insert(&t3r_ht[2], huff_ctab2[a][b][c][d],
                      huff_ltab1_2[a][b][c][d] & 0xff, sym);
      }
    /* books 3/4: absolute quadruplets 0..2 plus sign bits */
    for (a = 0; a < 3; a++) for (b = 0; b < 3; b++)
      for (c = 0; c < 3; c++) for (d = 0; d < 3; d++) {
        int sym = ((a * 3 + b) * 3 + c) * 3 + d;
        t3r_ht_insert(&t3r_ht[3], huff_ctab3[a][b][c][d],
                      huff_ltab3_4[a][b][c][d] >> 8, sym);
        t3r_ht_insert(&t3r_ht[4], huff_ctab4[a][b][c][d],
                      huff_ltab3_4[a][b][c][d] & 0xff, sym);
      }
    /* books 5/6: signed pairs indexed by value+4 in -4..4 */
    for (a = 0; a < 9; a++) for (b = 0; b < 9; b++) {
        int sym = a * 9 + b;
        t3r_ht_insert(&t3r_ht[5], huff_ctab5[a][b],
                      huff_ltab5_6[a][b] >> 8, sym);
        t3r_ht_insert(&t3r_ht[6], huff_ctab6[a][b],
                      huff_ltab5_6[a][b] & 0xff, sym);
    }
    /* books 7/8: absolute pairs 0..7 */
    for (a = 0; a < 8; a++) for (b = 0; b < 8; b++) {
        int sym = a * 8 + b;
        t3r_ht_insert(&t3r_ht[7], huff_ctab7[a][b],
                      huff_ltab7_8[a][b] >> 8, sym);
        t3r_ht_insert(&t3r_ht[8], huff_ctab8[a][b],
                      huff_ltab7_8[a][b] & 0xff, sym);
    }
    /* books 9/10: absolute pairs 0..12 */
    for (a = 0; a < 13; a++) for (b = 0; b < 13; b++) {
        int sym = a * 13 + b;
        t3r_ht_insert(&t3r_ht[9], huff_ctab9[a][b],
                      huff_ltab9_10[a][b] >> 8, sym);
        t3r_ht_insert(&t3r_ht[10], huff_ctab10[a][b],
                      huff_ltab9_10[a][b] & 0xff, sym);
    }
    /* book 11 / ESC: capped absolute pair 0..16 */
    for (a = 0; a < 17; a++) for (b = 0; b < 17; b++) {
        int sym = a * 17 + b;
        t3r_ht_insert(&t3r_ht[11], huff_ctab11[a][b],
                      huff_ltab11[a][b], sym);
    }
    /* scalefactor DPCM codebook: store the table index i (0..120); the
     * caller maps it to delta = i - 60.  Indices (not signed deltas) are
     * stored so the generic decoder's sym>=0 leaf test stays valid. */
    for (i = 0; i < 121; i++)
        t3r_ht_insert(&t3r_ht[12], huff_ctabscf[i], huff_ltabscf[i], i);
}

/* ---------------- syntax walk result ------------------------------------ */

typedef struct {
    int sync;
    int adts_id;
    int profile;
    int sfi;
    int cfg;
    int frame_len;
    int prot;
} T3rAdts;

typedef struct {
    int walk_ok;
    int adts_ok;
    int order_ok;
    int n_audio_elements;
    int sce_tag;
    int cpe_tag;
    int cpe_common_window;
    int ms_digest;
    int fill_elements;
    int fill_payload_bytes;
    int end_count;
    int align_zero;
    unsigned final_bitpos;
    unsigned raw_bits;
    int parsed_block_type[3];   /* per physical channel 0=C,1=L,2=R */
    int coeff_checked_channels;
    int coeff_checked;
    int coeff_mismatches;
    int mis_ch[3];
    int first_mis_ch;
    int first_mis_idx;
    int first_mis_dec;
    int first_mis_exp;
    int reader_err;
    int err_stage;
    unsigned err_pos;
} T3rWalk;

static int t3r_parse_adts(const unsigned char *f, unsigned n, T3rAdts *a)
{
    T3BR r;
    memset(&r, 0, sizeof(r));
    r.base = f; r.nbytes = n;
    memset(a, 0, sizeof(*a));
    a->sync = (int)t3br_bits(&r, 12);
    a->adts_id = (int)t3br_bits(&r, 1);
    (void)t3br_bits(&r, 2); /* layer */
    a->prot = (int)t3br_bits(&r, 1);
    a->profile = (int)t3br_bits(&r, 2);
    a->sfi = (int)t3br_bits(&r, 4);
    (void)t3br_bits(&r, 1); /* private */
    a->cfg = (int)t3br_bits(&r, 3);
    (void)t3br_bits(&r, 1); /* original */
    (void)t3br_bits(&r, 1); /* home */
    (void)t3br_bits(&r, 1); /* copyright id bit */
    (void)t3br_bits(&r, 1); /* copyright start */
    a->frame_len = (int)t3br_bits(&r, 13);
    (void)t3br_bits(&r, 11); /* buffer fullness */
    (void)t3br_bits(&r, 2);  /* raw data blocks */
    return r.err ? -1 : 0;
}

/* Parse ICS info; returns block type (0 long/start, 2 short, 3 stop) and
 * the max_sfb value written in the stream.  For short blocks the number of
 * grouped windows is taken from the observation layout (the grouping mask
 * itself is also consumed). */
typedef struct { int blockType; int maxSfb; int nGroups; int groupingMask; } T3rIcs;

static T3rIcs t3r_walk_ics(T3BR *r, const Task3FrameStats *st, int ch,
                           T3rWalk *w)
{
    T3rIcs ics;
    int reserved = (int)t3br_bits(r, 1);
    ics.blockType = (int)t3br_bits(r, 2);
    (void)t3br_bits(r, 1); /* window shape */
    ics.nGroups = 1;
    ics.groupingMask = 0;
    if (ics.blockType == 2) {
        ics.maxSfb = (int)t3br_bits(r, 4);
        ics.groupingMask = (int)t3br_bits(r, 7);
        /* grouped layout: sfb_cnt = nGroups * shortSfbPerGroup (14 at 48k) */
        if (st && ch >= 0 && ch < 3 && st->sfb_per_group[ch] > 0)
            ics.nGroups = st->sfb_cnt[ch] / st->sfb_per_group[ch];
    } else {
        ics.maxSfb = (int)t3br_bits(r, 6);
        (void)t3br_bits(r, 1); /* predictor data present = 0 */
    }
    if (reserved != 0) w->walk_ok = 0;
    if (ch >= 0 && ch < 3) w->parsed_block_type[ch] = ics.blockType;
    return ics;
}

static void t3r_walk_tns(T3BR *r, int blockType)
{
    int present = (int)t3br_bits(r, 1);
    int isShort = (blockType == 2);
    int nWin = isShort ? 8 : 1;
    int wi;
    if (!present) return;
    for (wi = 0; wi < nWin; wi++) {
        int active = (int)t3br_bits(r, isShort ? 1 : 2);
        if (!active) continue;
        (void)t3br_bits(r, 1);                 /* coef resolution indicator */
        (void)t3br_bits(r, isShort ? 4 : 6);  /* length */
        int order = (int)t3br_bits(r, isShort ? 3 : 5);
        if (order > 0) {
            int dir = (int)t3br_bits(r, 1);
            int comp = (int)t3br_bits(r, 1);
            int coefRes = isShort ? 3 : 4;
            int coefBits = coefRes - comp;
            int k;
            (void)dir;
            if (coefBits < 2 || coefBits > 4) { r->err = 1; return; }
            for (k = 0; k < order; k++) (void)t3br_bits(r, coefBits);
        }
    }
}

typedef struct { int cb; int cnt; int sfbStart; } T3rSection;

/* Decode one spectral group of `n` coefficients for codebook cb and store
 * signed values into out[0..n).  Mirrors codeValues()/the AAC syntax. */
static void t3r_decode_group(T3BR *r, int cb, int n, int *out)
{
    int i;
    memset(out, 0, (size_t)n * sizeof(int));
    if (cb == 0) return;

    if (cb == 1 || cb == 2) {
        for (i = 0; i < n; i += 4) {
            int sym = t3r_ht_decode(r, &t3r_ht[cb]);
            if (sym < 0) { r->err = 1; return; }
            out[i + 0] = (sym / 27) - 1;
            out[i + 1] = ((sym / 9) % 3) - 1;
            out[i + 2] = ((sym / 3) % 3) - 1;
            out[i + 3] = (sym % 3) - 1;
        }
    } else if (cb == 3 || cb == 4) {
        int absv[4], ns = 0, sw, si, k;
        int sym = t3r_ht_decode(r, &t3r_ht[cb]);
        if (sym < 0) { r->err = 1; return; }
        absv[0] = sym / 27; absv[1] = (sym / 9) % 3;
        absv[2] = (sym / 3) % 3; absv[3] = sym % 3;
        for (k = 0; k < 4; k++) if (absv[k] != 0) ns++;
        sw = ns ? (int)t3br_bits(r, ns) : 0;
        for (k = 0, si = 0; k < 4; k++) {
            int sgn = 0;
            if (absv[k] != 0) { sgn = (sw >> (ns - 1 - si)) & 1; si++; }
            out[k] = sgn ? -absv[k] : absv[k];
        }
    } else if (cb == 5 || cb == 6) {
        for (i = 0; i < n; i += 2) {
            int sym = t3r_ht_decode(r, &t3r_ht[cb]);
            if (sym < 0) { r->err = 1; return; }
            out[i + 0] = (sym / 9) - 4;
            out[i + 1] = (sym % 9) - 4;
        }
    } else if (cb == 7 || cb == 8 || cb == 9 || cb == 10) {
        int base = (cb <= 8) ? 8 : 13;
        for (i = 0; i < n; i += 2) {
            int absv[2], ns = 0, sw, si, k;
            int sym = t3r_ht_decode(r, &t3r_ht[cb]);
            if (sym < 0) { r->err = 1; return; }
            absv[0] = sym / base; absv[1] = sym % base;
            for (k = 0; k < 2; k++) if (absv[k] != 0) ns++;
            sw = ns ? (int)t3br_bits(r, ns) : 0;
            for (k = 0, si = 0; k < 2; k++) {
                int sgn = 0;
                if (absv[k] != 0) { sgn = (sw >> (ns - 1 - si)) & 1; si++; }
                out[i + k] = sgn ? -absv[k] : absv[k];
            }
        }
    } else if (cb == 11) {
        for (i = 0; i < n; i += 2) {
            int absv[2], orig[2], signs[2], ns = 0, sw, si, k;
            int sym = t3r_ht_decode(r, &t3r_ht[11]);
            if (sym < 0) { r->err = 1; return; }
            absv[0] = sym / 17; absv[1] = sym % 17;
            orig[0] = absv[0]; orig[1] = absv[1];
            for (k = 0; k < 2; k++) if (absv[k] != 0) ns++;
            sw = ns ? (int)t3br_bits(r, ns) : 0;
            for (k = 0, si = 0; k < 2; k++) {
                int sgn = 0;
                if (absv[k] != 0) { sgn = (sw >> (ns - 1 - si)) & 1; si++; }
                signs[k] = sgn;
            }
            for (k = 0; k < 2; k++) {
                int v = orig[k];
                if (v >= 16) {
                    int n1 = 0, b;
                    do { b = (int)t3br_bits(r, 1); if (r->err) return;
                         if (b == 1) n1++; } while (b == 1);
                    n1 += 4;
                    {
                        unsigned off = t3br_bits(r, n1);
                        if (r->err) return;
                        v = (int)((1u << n1) + off);
                    }
                }
                out[i + k] = signs[k] ? -v : v;
            }
        }
    } else {
        r->err = 1;
    }
}

/* Walk one individual channel stream (after the element header and, for a
 * CPE, the common ICS/MS).  `commonIcs` is the ICS parsed once for a CPE
 * (commonWindow=1); for an SCE (commonWindow=0) the ICS is parsed here.
 * If st is non-NULL the decoded spectrum is compared with the observation
 * snapshot for physical channel `ch`. */
static void t3r_walk_channel(T3BR *r, int commonWindow, int ch,
                            const T3rIcs *commonIcs,
                            const Task3FrameStats *st, T3rWalk *w)
{
    T3rIcs icsLocal;
    const T3rIcs *ics;
    int blockType;
    int sectionTarget;
    T3rSection secs[T3_OBS_SFB_MAX + 4];
    int nSec = 0;
    int si;
    int decoded[T3_OBS_FRAME];
    unsigned char covered[T3_OBS_FRAME];

    (void)t3br_bits(r, 8);                 /* global gain */
    if (commonWindow) {
        ics = commonIcs;
        blockType = ics->blockType;
    } else {
        icsLocal = t3r_walk_ics(r, st, ch, w);
        ics = &icsLocal;
        blockType = ics->blockType;
    }
    sectionTarget = ics->maxSfb * ics->nGroups;

    /* section data: the sections partition exactly max_sfb*nGroups SFBs.
     * For short windows the grouped SFB layout leaves a per-group stride
     * (the full short SFB count, e.g. 14 at 48 kHz) between groups. */
    {
        int groupStride = (blockType == 2 && st && ch >= 0 && ch < 3 &&
                           st->sfb_per_group[ch] > 0)
                          ? st->sfb_per_group[ch] : ics->maxSfb;
        int g = 0, inGroup = 0, totalParsed = 0;
        while (totalParsed < sectionTarget) {
            int cb = (int)t3br_bits(r, 4);
            int escVal = (blockType == 2) ? 7 : 31;
            int lenBits = (blockType == 2) ? 3 : 5;
            int cnt = 0, l;
            do {
                l = (int)t3br_bits(r, lenBits);
                cnt += l;
                if (r->err) return;
            } while (l >= escVal);
            if (nSec < T3_OBS_SFB_MAX + 4) {
                secs[nSec].cb = cb;
                secs[nSec].cnt = cnt;
                secs[nSec].sfbStart = g * groupStride + inGroup;
                nSec++;
            }
            inGroup += cnt;
            totalParsed += cnt;
            if (inGroup >= ics->maxSfb) { g++; inGroup = 0; }
            if (r->err) return;
            if (cnt == 0) { r->err = 1; w->walk_ok = 0; return; }
        }
    }

    /* scale factor data: one Huffman delta per SFB in non-zero sections */
    for (si = 0; si < nSec; si++) {
        int j;
        if (secs[si].cb != 0) {
            for (j = 0; j < secs[si].cnt; j++) {
                int idx = t3r_ht_decode(r, &t3r_ht[12]);
                int d = idx - 60;
                if (idx < 0 || idx > 120 || d < -60 || d > 60 || r->err) {
                    r->err = 1; w->walk_ok = 0; w->err_stage = 20;
                    w->err_pos = r->bitpos; return;
                }
            }
        }
    }

    (void)t3br_bits(r, 1);                  /* pulse data present = 0 */
    t3r_walk_tns(r, blockType);
    (void)t3br_bits(r, 1);                  /* gain control present = 0 */
    if (r->err) { w->walk_ok = 0; w->err_stage = 30; w->err_pos = r->bitpos; return; }

    /* spectral data + cross-check against the encoder's final quant spec */
    memset(decoded, 0, sizeof(decoded));
    memset(covered, 0, sizeof(covered));
    for (si = 0; si < nSec; si++) {
        int cb = secs[si].cb;
        int j;
        for (j = 0; j < secs[si].cnt; j++) {
            int sfb = secs[si].sfbStart + j;
            int width;
            int groupSize = (cb == 1 || cb == 2 || cb == 3 || cb == 4) ? 4 : 2;
            int pos;
            if (st && ch >= 0 && ch < 3 && sfb < st->sfb_cnt[ch])
                width = st->sfb_off[ch][sfb + 1] - st->sfb_off[ch][sfb];
            else
                width = 0;
            for (pos = 0; pos < width; pos += groupSize) {
                int grp = width - pos;
                int tmp[4];
                int k;
                if (grp > groupSize) grp = groupSize;
                t3r_decode_group(r, cb, grp, tmp);
                if (r->err) { w->walk_ok = 0; w->err_stage = 40; w->err_pos = r->bitpos; return; }
                for (k = 0; k < grp; k++) {
                    int line = st->sfb_off[ch][sfb] + pos + k;
                    decoded[line] = tmp[k];
                    if (line < T3_OBS_FRAME) covered[line] = 1;
                }
            }
        }
    }

    if (st && ch >= 0 && ch < 3) {
        int i;
        w->coeff_checked_channels++;
        for (i = 0; i < T3_OBS_FRAME; i++) {
            if (!covered[i])
                continue;   /* not part of this frame's encoded SFB range */
            w->coeff_checked++;
            if (decoded[i] != (int)st->quant[ch][i]) {
                w->coeff_mismatches++;
                w->mis_ch[ch]++;
                if (w->coeff_mismatches == 1) {
                    w->first_mis_ch = ch; w->first_mis_idx = i;
                    w->first_mis_dec = decoded[i];
                    w->first_mis_exp = (int)st->quant[ch][i];
                }
            }
        }
    }
}

/* Walk one complete access unit.  `frame` is the returned output bytes;
 * adts selects the 7-byte ADTS header.  `st` is the matching observation
 * snapshot (may be NULL for structure-only walks). */
static int t3r_walk_frame(const unsigned char *frame, unsigned nbytes,
                          int adts, const Task3FrameStats *st, T3rWalk *w)
{
    T3BR r;
    T3rAdts ad;
    const unsigned char *raw;
    unsigned rawBytes;
    int rc;

    t3r_build_trees();
    memset(w, 0, sizeof(*w));
    w->walk_ok = 1;

    if (adts) {
        if (nbytes < 7 || t3r_parse_adts(frame, nbytes, &ad) != 0) {
            w->walk_ok = 0; w->reader_err = 1; return -1;
        }
        w->adts_ok = (ad.sync == 0xFFF && ad.profile == 1 && ad.sfi == 3 &&
                      ad.cfg == 3 && (unsigned)ad.frame_len == nbytes);
        if (!w->adts_ok) w->walk_ok = 0;
        raw = frame + 7;
        rawBytes = nbytes - 7;
        w->raw_bits = rawBytes * 8u;
    } else {
        raw = frame;
        rawBytes = nbytes;
        w->raw_bits = rawBytes * 8u;
    }

    memset(&r, 0, sizeof(r));
    r.base = raw; r.nbytes = rawBytes;

    w->order_ok = 1;
    {
        int seenSce = 0, seenCpe = 0;
    for (;;) {
        int id;
        if (r.bitpos + 3 > r.nbytes * 8u) { w->walk_ok = 0; w->reader_err = 1; break; }
        id = (int)t3br_bits(&r, 3);
        if (r.err) { w->walk_ok = 0; w->reader_err = 1; break; }

        if (id == T3R_ID_END) {
            w->end_count++;
            break;
        }
        if (id == T3R_ID_FIL) {
            int cnt = (int)t3br_bits(&r, 4);
            int payload = cnt;
            w->fill_elements++;
            if (cnt == 15) {
                int esc = (int)t3br_bits(&r, 8);
                payload = 15 + (esc - 1);
            }
            {
                int i;
                for (i = 0; i < payload; i++) (void)t3br_bits(&r, 8);
            }
            w->fill_payload_bytes += payload;
            if (r.err) { w->walk_ok = 0; w->reader_err = 1; break; }
            continue;
        }

        if (id == T3R_ID_SCE) {
            int tag = (int)t3br_bits(&r, 4);
            if (seenCpe) w->order_ok = 0;
            seenSce = 1;
            w->n_audio_elements++;
            w->sce_tag = tag;
            t3r_walk_channel(&r, 0, 0, 0, st, w);
            if (r.err) { w->walk_ok = 0; w->reader_err = 1; break; }
        } else if (id == T3R_ID_CPE) {
            int tag = (int)t3br_bits(&r, 4);
            int common = (int)t3br_bits(&r, 1);
            T3rIcs ics = t3r_walk_ics(&r, st, 1, w);
            w->parsed_block_type[2] = ics.blockType;
            if (!seenSce) w->order_ok = 0;
            seenCpe = 1;
            w->n_audio_elements++;
            w->cpe_tag = tag;
            w->cpe_common_window = common;
            w->ms_digest = (int)t3br_bits(&r, 2);
            if (w->ms_digest == 1 && st) {
                int offs = 0;
                for (offs = 0; offs < st->sfb_cnt[1]; offs += st->sfb_per_group[1]) {
                    int s;
                    for (s = 0; s < st->max_sfb_per_group[1]; s++)
                        (void)t3br_bits(&r, 1);
                }
            }
            t3r_walk_channel(&r, 1, 1, &ics, st, w);
            if (r.err) { w->walk_ok = 0; w->reader_err = 1; break; }
            t3r_walk_channel(&r, 1, 2, &ics, st, w);
            if (r.err) { w->walk_ok = 0; w->reader_err = 1; break; }
        } else {
            w->walk_ok = 0; w->reader_err = 1;
            break;
        }
    }
    } /* order tracking block */

    if (w->end_count != 1) w->walk_ok = 0;

    /* byte alignment after ID_END must be zero padding and reach the end */
    while (w->walk_ok && (r.bitpos & 7u)) {
        int b = (int)t3br_bits(&r, 1);
        if (b != 0) w->align_zero = 0;
        else w->align_zero = 1;
    }
    if (r.err) { w->walk_ok = 0; w->reader_err = 1; }
    w->final_bitpos = r.bitpos;
    if (r.bitpos != w->raw_bits) w->walk_ok = 0;

    rc = w->walk_ok ? 0 : -1;
    return rc;
}

#endif /* TASK_SUPPORT_TARGET_READER_H */
