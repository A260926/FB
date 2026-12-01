/*
 * aac960_gen.c - C raw-AU generator for the 960/120 contract tests.
 * See aac960_gen.h for the field provenance.  The bit writer is MSB-first
 * like the Helix BitStreamInfo reader; Huffman codes are recovered by
 * inverting the library canonical tables.
 */
#include "aac960_gen.h"
#include "coder.h"
#include "aac960.h"

#include <string.h>
#include <math.h>

/* ------------------------------- bit writer ------------------------------ */

typedef struct {
    unsigned char *buf;
    int cap;
    int bits;
} BW;

static void bwInit(BW *w, unsigned char *buf, int cap)
{
    w->buf = buf; w->cap = cap; w->bits = 0;
    memset(buf, 0, (size_t)cap);
}

static void bwPut(BW *w, unsigned int v, int n)
{
    int i;
    for (i = n - 1; i >= 0; i--) {
        if ((v >> i) & 1u)
            w->buf[w->bits >> 3] |= (unsigned char)(1u << (7 - (w->bits & 7)));
        w->bits++;
        if ((w->bits >> 3) >= w->cap) {
            /* caller sized the buffer generously; never silently overflow */
            w->bits = w->cap * 8;
            return;
        }
    }
}

static int bwBytes(BW *w)
{
    while (w->bits & 7)
        bwPut(w, 0, 1);
    return w->bits >> 3;
}

/* --------------------------- Huffman inverses ---------------------------- */

typedef struct { int len; unsigned code; } HCode;

/* Canonical code for a CB1 signed quad tuple (each component in {-1,0,+1},
 * the CB1 table packs signed values directly with sign-count field 0). */
static HCode cb1Code(int w, int x, int y, int z)
{
    const HuffInfo *hi = &huffTabSpecInfo[0];
    const signed short *map = huffTabSpec + hi->offset;
    unsigned start = 0;
    int ix = 0, L, j;
    for (L = 1; L <= 20; L++) {
        int cnt = hi->count[L - 1];
        for (j = 0; j < cnt; j++) {
            signed int v = (signed int)map[ix++];
            int W = ((signed int)v << 20) >> 29;
            int X = ((signed int)v << 23) >> 29;
            int Y = ((signed int)v << 26) >> 29;
            int Z = ((signed int)v << 29) >> 29;
            int sb = ((unsigned int)v << 17) >> 29;
            if (sb == 0 && W == w && X == x && Y == y && Z == z)
                return (HCode){ L, start + (unsigned)j };
        }
        start = (start + (unsigned)cnt) << 1;
    }
    return (HCode){ 0, 0 };
}

/* Canonical code for a scalefactor differential value. */
static HCode sfCode(int delta)
{
    const HuffInfo *hi = &huffTabScaleFactInfo;
    const signed short *map = huffTabScaleFact + hi->offset;
    unsigned start = 0;
    int ix = 0, L, j;
    for (L = 1; L <= 20; L++) {
        int cnt = hi->count[L - 1];
        for (j = 0; j < cnt; j++) {
            signed int v = (signed int)map[ix++];
            if (v == delta)
                return (HCode){ L, start + (unsigned)j };
        }
        start = (start + (unsigned)cnt) << 1;
    }
    return (HCode){ 0, 0 };
}

static void bwPutCode(BW *w, HCode c)
{
    if (c.len > 0)
        bwPut(w, c.code, c.len);
}

/* ------------------------------ geometry --------------------------------- */

int aac960GenRateIdx(int rate)
{
    switch (rate) {
        case 48000: return 3;
        case 44100: return 4;
        case 32000: return 5;
        case 22050: return 7;
        default:    return -1;
    }
}

int aac960GenConfigure(HAACDecoder d, int rate, int nChans)
{
    AACFrameInfo info;
    int idx = aac960GenRateIdx(rate);
    if (!d || idx < 0 || (nChans != 1 && nChans != 2))
        return -1;
    memset(&info, 0, sizeof(info));
    info.nChans = nChans;
    info.sampRateCore = rate;
    info.profile = AAC_PROFILE_LC;
    return AACSetRawBlockParamsEx(d, 0, &info, AAC960_FRAME_SAMPLES);
}

void aac960GenTonePattern(signed char *q, int winSeq, int seed)
{
    int N = (winSeq == 2) ? AAC960_FRAME_SAMPLES : AAC960_FRAME_SAMPLES;
    int win, k;
    unsigned r = (unsigned)(seed * 2654435761u + 0x9e3779b9u);
    memset(q, 0, (size_t)N);
    if (winSeq == 2) {
        /* one low tone per 120-sample short window, CB1-safe */
        for (win = 0; win < 8; win++) {
            int base = win * AAC960_SHORT_SAMPLES;
            int phase = (seed + win) & 3;
            q[base + 0]  = (phase & 1) ? 1 : -1;
            q[base + 4]  = 1;
            q[base + 8]  = (win & 1) ? -1 : 1;
            q[base + 12] = 1;
            /* spread a little energy into higher short bands so TNS/
             * grouping checks see non-zero spectra across the window */
            q[base + 28] = (r & 1) ? 1 : -1;
            q[base + 32] = 1;
            r = r * 1664525u + 1013904223u;
        }
    } else {
        /* long frame: low-bin tone plus energy spread across the first
         * ~40 bands so long TNS regions are non-empty */
        q[0]  = (seed & 1) ? 1 : -1;
        q[4]  = 1;
        q[8]  = (seed & 2) ? 1 : -1;
        q[12] = 1;
        for (k = 24; k < 420; k += 4) {
            r = r * 1664525u + 1013904223u;
            q[k] = (r & 3) == 0 ? (signed char)((r >> 2) & 1 ? 1 : -1) : 0;
        }
    }
}

int aac960GenContinuityCycle(Aac960GenFrame *frames, signed char *q[5], int rate)
{
    static signed char q0[AAC960_FRAME_SAMPLES];
    static signed char q1[AAC960_FRAME_SAMPLES];
    static signed char q2[AAC960_FRAME_SAMPLES];
    static signed char q3[AAC960_FRAME_SAMPLES];
    static signed char q4[AAC960_FRAME_SAMPLES];
    signed char *store[5] = { q0, q1, q2, q3, q4 };
    int seq[5]  = { 0, 1, 2, 3, 0 };
    int shape[5] = { 0, 0, 0, 0, 1 };
    int i;
    for (i = 0; i < 5; i++) {
        memset(&frames[i], 0, sizeof(frames[i]));
        frames[i].rate = rate;
        frames[i].nChans = 1;
        frames[i].winSeq = seq[i];
        frames[i].winShape = shape[i];
        frames[i].maxSFB = (seq[i] == 2) ? 8 : 16;
        frames[i].sfGroup = 0;          /* 8 singleton short groups */
        frames[i].globalGain = 168;     /* healthy but unclipped level (validated <=1 LSB vs ref) */
        frames[i].qL = store[i];
        aac960GenTonePattern(store[i], seq[i], 100 + i);
        q[i] = store[i];
    }
    return 5;
}

/* --------------------------- group / section ----------------------------- */

static void groupLayout(unsigned sfGroup, int *nGroups, int glen[8])
{
    int g, mask = 0x40;
    *nGroups = 1;
    glen[0] = 1;
    for (g = 0; g < 7; g++) {
        if (sfGroup & (unsigned)mask) {
            glen[*nGroups - 1]++;
        } else {
            (*nGroups)++;
            glen[*nGroups - 1] = 1;
        }
        mask >>= 1;
    }
}

static void putSectLen(BW *w, int len, int bits)
{
    int esc = (1 << bits) - 1;
    while (len >= esc) {
        bwPut(w, (unsigned)esc, bits);
        len -= esc;
    }
    bwPut(w, (unsigned)len, bits);
}

/* Emit section_data for one channel: runs of equal codebook per group. */
static void emitSections(BW *w, const Aac960GenFrame *f, const unsigned char *cb)
{
    int seq = f->winSeq;
    int sectBits = (seq == 2) ? 3 : 5;
    int nGroups = 1, glen[8] = {1,1,1,1,1,1,1,1};
    int gp, b;
    if (seq == 2)
        groupLayout(f->sfGroup, &nGroups, glen);
    (void)glen;
    for (gp = 0; gp < nGroups; gp++) {
        b = 0;
        while (b < f->maxSFB) {
            int c = cb ? cb[b] : 1;
            int run = 1;
            while (b + run < f->maxSFB && (cb ? cb[b + run] : 1) == c)
                run++;
            bwPut(w, (unsigned)c & 0xf, 4);
            putSectLen(w, run, sectBits);
            b += run;
        }
    }
}

/* Emit scale_factor_data for one channel.  Returns nothing; consumes the
 * same group*maxSFB order as the decoder. */
static void emitScaleFactors(BW *w, const Aac960GenFrame *f,
                             const unsigned char *cb)
{
    int seq = f->winSeq;
    int nGroups = 1, glen[8] = {1,1,1,1,1,1,1,1};
    int gp, b, pnsSeen = 0;
    if (seq == 2)
        groupLayout(f->sfGroup, &nGroups, glen);
    (void)glen;
    for (gp = 0; gp < nGroups; gp++) {
        for (b = 0; b < f->maxSFB; b++) {
            int c = cb ? cb[b] : 1;
            if (c == 0)
                continue;               /* inactive band: no sf bits */
            if (c == 13) {
                if (!pnsSeen) {
                    bwPut(w, (unsigned)(f->pnsEnergy9 ? f->pnsEnergy9 :
                                        (f->globalGain + 346)), 9);
                    pnsSeen = 1;
                } else {
                    HCode hc = sfCode(0);
                    bwPutCode(w, hc);
                }
            } else if (c == 14 || c == 15) {
                HCode hc = sfCode(f->isDelta ? f->isDelta : -2);
                bwPutCode(w, hc);
            } else {
                HCode hc = sfCode(0);  /* differential delta 0 */
                bwPutCode(w, hc);
            }
        }
    }
}

/* Emit TNS data matching DecodeTNSInfo.  Uses simple presets. */
static void emitTns(BW *w, const Aac960GenFrame *f, const Aac960Geom *G)
{
    int seq = f->winSeq;
    bwPut(w, 1, 1);                    /* tns_data_present */
    if (seq == 2) {
        int win;
        for (win = 0; win < 8; win++) {
            int length, order = 2;
            int coefs[2] = { 1, -1 };
            int i;
            bwPut(w, 1, 1);            /* numFilt[win] = 1 */
            bwPut(w, 0, 1);            /* coefRes = 3 (bit+3) */
            length = (f->tnsPreset == 2) ? 3 : 4;   /* SFB bands from top */
            if (length > G->nSfbShort) length = G->nSfbShort;
            bwPut(w, (unsigned)length, 4);
            bwPut(w, (unsigned)order, 3);
            bwPut(w, 0, 1);            /* dir = forward */
            bwPut(w, 0, 1);            /* compress = 0 -> 3-bit coefs */
            for (i = 0; i < order; i++)
                bwPut(w, (unsigned)(coefs[i] & 0x7), 3);
        }
    } else {
        int numFilt = 1, order = 2, length;
        int coefs[2] = { 1, -1 };
        int i;
        bwPut(w, (unsigned)numFilt, 2);
        bwPut(w, 0, 1);                /* coefRes[0] = 3 */
        if (f->tnsPreset == 1)
            length = 12;               /* high bands (around SFB 37..40) */
        else
            length = 40;               /* broad low/mid region (9..40) */
        if (length > G->nSfbLong) length = G->nSfbLong;
        bwPut(w, (unsigned)length, 6);
        bwPut(w, (unsigned)order, 5);
        bwPut(w, 0, 1);                /* dir */
        bwPut(w, 0, 1);                /* compress */
        for (i = 0; i < order; i++)
            bwPut(w, (unsigned)(coefs[i] & 0x7), 3);
    }
}

/* Emit spectral data for one channel (CB1 bands only). */
static void emitSpectrum(BW *w, const Aac960GenFrame *f, const Aac960Geom *G,
                         const unsigned char *cb, const signed char *q)
{
    int seq = f->winSeq;
    int sectBits = (seq == 2) ? 3 : 5;
    int nGroups = 1, glen[8] = {1,1,1,1,1,1,1,1};
    int gp, sfb, win, k, winBase = 0;
    const int *tab = (seq == 2) ? G->sfbShort : G->sfbLong;
    int nShort = G->shortN;
    (void)sectBits;
    if (seq == 2)
        groupLayout(f->sfGroup, &nGroups, glen);
    for (gp = 0; gp < nGroups; gp++) {
        for (sfb = 0; sfb < f->maxSFB; sfb++) {
            int c = cb ? cb[sfb] : 1;
            int width = tab[sfb + 1] - tab[sfb];
            if (c != 1)
                continue;            /* only CB1 quads are generated */
            for (win = 0; win < glen[gp]; win++) {
                int physWin = winBase + win;
                for (k = 0; k < width; k += 4) {
                    int qi[4], t;
                    for (t = 0; t < 4; t++) {
                        int idx = (seq == 2)
                            ? physWin * nShort + tab[sfb] + k + t
                            : tab[sfb] + k + t;
                        qi[t] = q ? q[idx] : 0;
                    }
                    bwPutCode(w, cb1Code(qi[0], qi[1], qi[2], qi[3]));
                }
            }
        }
        winBase += glen[gp];
    }
}

/* Emit the part of an individual channel stream after global_gain:
 * sections, scalefactors, pulse/TNS/gain flags and spectral data. */
static void emitChannelBody(BW *w, const Aac960GenFrame *f, const Aac960Geom *G, int ch)
{
    const unsigned char *cb = (ch == 1 && f->cbR) ? f->cbR : f->cbL;
    const signed char *q = (ch == 1 && f->qR) ? f->qR : f->qL;
    emitSections(w, f, cb);
    emitScaleFactors(w, f, cb);
    bwPut(w, 0, 1);                    /* pulse_data_present */
    if (f->tns)
        emitTns(w, f, G);
    else
        bwPut(w, 0, 1);                /* tns_data_present */
    bwPut(w, 0, 1);                    /* gain_control_data_present */
    emitSpectrum(w, f, G, cb, q);
}

/* Emit a full CPE individual channel stream (global_gain then body). */
static void emitChannelStream(BW *w, const Aac960GenFrame *f, const Aac960Geom *G, int ch)
{
    bwPut(w, (unsigned)f->globalGain & 0xff, 8);
    emitChannelBody(w, f, G, ch);
}

int aac960GenBuild(unsigned char *out, int cap, const Aac960GenFrame *f)
{
    BW w;
    int idx;
    const Aac960Geom *G;
    if (!out || !f || cap < 64)
        return -1;
    idx = aac960GenRateIdx(f->rate);
    if (idx < 0)
        return -1;
    G = AAC960GeomForIdx(idx);
    if (!G)
        return -1;
    if (f->winSeq < 0 || f->winSeq > 3 || f->winShape > 1)
        return -1;
    if (f->maxSFB <= 0 || f->maxSFB > (f->winSeq == 2 ? G->nSfbShort : G->nSfbLong))
        return -1;

    bwInit(&w, out, cap);

    if (f->nChans == 1) {
        bwPut(&w, AAC_ID_SCE, 3);      /* element id */
        bwPut(&w, 0, 4);               /* instance tag */
        /* individual_channel_stream: global_gain precedes ICS info */
        bwPut(&w, (unsigned)f->globalGain & 0xff, 8);
        /* ICS info (SCE has no common window) */
        bwPut(&w, 0, 1);               /* ics_reserved */
        bwPut(&w, (unsigned)f->winSeq, 2);
        bwPut(&w, (unsigned)f->winShape, 1);
        if (f->winSeq == 2) {
            bwPut(&w, (unsigned)f->maxSFB, 4);
            bwPut(&w, f->sfGroup & 0x7f, 7);
        } else {
            bwPut(&w, (unsigned)f->maxSFB, 6);
            bwPut(&w, 0, 1);           /* predictor_data_present */
        }
        emitChannelBody(&w, f, G, 0);
    } else {
        int gp, b;
        bwPut(&w, AAC_ID_CPE, 3);      /* channel pair element */
        bwPut(&w, 0, 4);               /* instance tag */
        bwPut(&w, 1, 1);               /* common_window = 1 */
        /* common ICS info */
        bwPut(&w, 0, 1);               /* ics_reserved */
        bwPut(&w, (unsigned)f->winSeq, 2);
        bwPut(&w, (unsigned)f->winShape, 1);
        if (f->winSeq == 2) {
            bwPut(&w, (unsigned)f->maxSFB, 4);
            bwPut(&w, f->sfGroup & 0x7f, 7);
        } else {
            bwPut(&w, (unsigned)f->maxSFB, 6);
            bwPut(&w, 0, 1);           /* predictor */
        }
        /* mid-side mask presence */
        bwPut(&w, (unsigned)(f->msMaskPresent & 3), 2);
        if (f->msMaskPresent == 1) {
            int nGroups = 1, glen[8] = {1,1,1,1,1,1,1,1};
            int bitOff = 0;
            if (f->winSeq == 2)
                groupLayout(f->sfGroup, &nGroups, glen);
            for (gp = 0; gp < nGroups; gp++) {
                for (b = 0; b < f->maxSFB; b++) {
                    unsigned bit = 0;
                    if (f->msMaskBits)
                        bit = (f->msMaskBits[bitOff >> 3] >> (bitOff & 7)) & 1u;
                    bwPut(&w, bit, 1);
                    bitOff++;
                }
            }
        }
        /* left then right individual channel streams */
        emitChannelStream(&w, f, G, 0);
        emitChannelStream(&w, f, G, 1);
    }

    bwPut(&w, AAC_ID_END, 3);          /* end of raw_data_block */
    return bwBytes(&w);
}

int aac960GenBuild1024Tone(unsigned char *out, int cap,
                           const signed char *q, int gg)
{
    BW w;
    int sfb, k;
    static const int tab[5] = { 0, 4, 8, 12, 16 };
    if (!out || !q || cap < 128)
        return -1;
    bwInit(&w, out, cap);
    bwPut(&w, AAC_ID_SCE, 3);
    bwPut(&w, 0, 4);
    bwPut(&w, (unsigned)gg & 0xff, 8);
    bwPut(&w, 0, 1);                   /* ics_reserved */
    bwPut(&w, 0, 2);                   /* ONLY_LONG */
    bwPut(&w, 0, 1);                   /* sine window */
    bwPut(&w, 4, 6);                   /* maxSFB = 4 */
    bwPut(&w, 0, 1);                   /* predictor absent */
    bwPut(&w, 1, 4);                   /* one CB1 section */
    putSectLen(&w, 4, 5);
    for (sfb = 0; sfb < 4; sfb++)
        bwPutCode(&w, sfCode(0));      /* delta-0 scalefactors */
    bwPut(&w, 0, 1);                   /* pulse */
    bwPut(&w, 0, 1);                   /* TNS */
    bwPut(&w, 0, 1);                   /* gain control */
    for (sfb = 0; sfb < 4; sfb++) {
        int width = tab[sfb + 1] - tab[sfb];
        for (k = 0; k < width; k += 4) {
            int qi[4], t;
            for (t = 0; t < 4; t++)
                qi[t] = q[tab[sfb] + k + t];
            bwPutCode(&w, cb1Code(qi[0], qi[1], qi[2], qi[3]));
        }
    }
    bwPut(&w, AAC_ID_END, 3);
    return bwBytes(&w);
}
