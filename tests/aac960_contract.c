/*
 * aac960_contract.c - contract tests for the 960-sample raw AAC-LC mode.
 *
 * Registers three groups consumed by task_support/driver.c:
 *   geometry   - API validation, history/flush semantics, geometry tables,
 *                rate/channel matrix, legacy-1024 parity
 *   spectrum   - generated raw AUs through AACDecode(): direct-double-MDCT
 *                reference comparison (<=8 LSB), nonzero spectra, long/short/
 *                grouped windows, TNS at different bands, PNS, MS and intensity
 *                stereo, high-amplitude saturation
 *   continuity - long->start->short->stop->long transitions (sin and KBD),
 *                mono and stereo cross-frame tails, two-handle interleaving
 *                with a 1024 instance, and flush-restart
 *
 * This file has no main(); task_support/driver.c provides it.
 */
#include "../task_support/check.h"

#include "aac960_gen.h"
#include "aac960_ref.h"
#include "aacdec.h"
#include "coder.h"
#include "aac960.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define C960 960

/* ------------------------------- helpers -------------------------------- */

static HAACDecoder make960(int rate, int nChans)
{
    HAACDecoder d = AACInitDecoder();
    if (!d) return 0;
    if (aac960GenConfigure(d, rate, nChans) != 0) {
        AACFreeDecoder(d);
        return 0;
    }
    return d;
}

static int decodeAu(HAACDecoder d, const unsigned char *au, int n, short *out)
{
    unsigned char *p = (unsigned char *)au;
    int left = n;
    int rc = AACDecode(d, &p, &left, out);
    if (rc != 0 || left != 0) {
        printf("  decodeAu failed rc=%d left=%d n=%d\n", rc, left, n);
        return -1;
    }
    return 0;
}

static PSInfoBase *psiOf(HAACDecoder d)
{
    return (PSInfoBase *)((AACDecInfo *)d)->psInfoBase;
}

static int countNonzero(const short *p, int n)
{
    int i, c = 0;
    for (i = 0; i < n; i++) if (p[i]) c++;
    return c;
}

static int peakAbs(const short *p, int n)
{
    int i, m = 0;
    for (i = 0; i < n; i++) { int a = abs((int)p[i]); if (a > m) m = a; }
    return m;
}

static int peakAbsInt(const int *p, int n)
{
    int i, m = 0;
    for (i = 0; i < n; i++) { int a = p[i] < 0 ? -p[i] : p[i]; if (a > m) m = a; }
    return m;
}

/* CB1-safe four-bin tone used by several single-frame checks. */
static void fourBinPattern(signed char *q)
{
    memset(q, 0, 960);
    q[0] = 1; q[4] = 1; q[8] = -1; q[12] = 1;
}

/* Deterministic sparse CB1-safe pattern spread over all 960 lines so that
 * wide TNS regions contain energy. */
static void fullPattern(signed char *q, int seed)
{
    unsigned r = (unsigned)(seed * 2246822519u + 3266489917u);
    int k;
    memset(q, 0, 960);
    for (k = 0; k < 960; k += 4) {
        r = r * 1664525u + 1013904223u;
        if ((r & 7u) == 0) {
            q[k] = (r & 1u) ? 1 : -1;
            if ((r >> 3) & 1u) q[k + 1] = (r >> 4) & 1u ? 1 : -1;
        }
    }
    q[0] = 1; q[4] = 1;
}

/* Build + decode one frame spec on a fresh handle; optionally render the
 * matching one-frame reference. Returns max abs diff (or -1 on failure). */
static int oneFrameRefDiff(const Aac960GenFrame *f, int nChans, short *got,
                           short *ref, int wantRef)
{
    unsigned char au[4096];
    HAACDecoder d = make960(f->rate, nChans);
    int n, rc;
    if (!d) return -100;
    n = aac960GenBuild(au, sizeof(au), f);
    if (n < 0) { AACFreeDecoder(d); return -101; }
    rc = decodeAu(d, au, n, got);
    if (rc != 0) { AACFreeDecoder(d); return -102; }
    if (wantRef) {
        if (nChans == 1) aac960RefRenderMono(f, 1, ref);
        else aac960RefRenderStereo(f, 1, ref);
    }
    AACFreeDecoder(d);
    return 0;
}

/* ----------------------------- geometry group ---------------------------- */

static int case_geom_tables(void)
{
    int idx;
    TASK_CHECK(AAC960_FRAME_SAMPLES == 960);
    TASK_CHECK(AAC960_SHORT_SAMPLES == 120);
    TASK_CHECK(AAC960_NUM_SHORT_WIN == 8);
    TASK_CHECK(8 * AAC960_SHORT_SAMPLES == AAC960_FRAME_SAMPLES);
    for (idx = 0; idx < NUM_SAMPLE_RATES; idx++) {
        const Aac960Geom *g = AAC960GeomForIdx(idx);
        int supported = (idx == 3 || idx == 4 || idx == 5 || idx == 7);
        if (!supported) {
            TASK_CHECK(g == 0);
            continue;
        }
        TASK_CHECK(g != 0);
        TASK_CHECK(g->frameN == 960);
        TASK_CHECK(g->shortN == 120);
        TASK_CHECK(g->numShort == 8);
        TASK_CHECK(g->sfbLong[g->nSfbLong] == 960);
        TASK_CHECK(g->sfbShort[g->nSfbShort] == 120);
        {
            int b;
            for (b = 0; b < g->nSfbLong; b++) {
                TASK_CHECK(g->sfbLong[b] < g->sfbLong[b + 1]);
                TASK_CHECK((g->sfbLong[b + 1] - g->sfbLong[b]) % 4 == 0);
            }
            for (b = 0; b < g->nSfbShort; b++) {
                TASK_CHECK(g->sfbShort[b] < g->sfbShort[b + 1]);
                TASK_CHECK((g->sfbShort[b + 1] - g->sfbShort[b]) % 4 == 0);
            }
        }
    }
    TASK_CHECK(AAC960RateSupported(48000) && AAC960RateSupported(44100));
    TASK_CHECK(AAC960RateSupported(32000) && AAC960RateSupported(22050));
    TASK_CHECK(!AAC960RateSupported(24000) && !AAC960RateSupported(16000));
    TASK_CHECK(AAC960ConfigValid(1, 48000, AAC_PROFILE_LC, 960));
    TASK_CHECK(AAC960ConfigValid(2, 44100, AAC_PROFILE_LC, 960));
    TASK_CHECK(AAC960ConfigValid(1, 32000, AAC_PROFILE_LC, 960));
    TASK_CHECK(AAC960ConfigValid(2, 22050, AAC_PROFILE_LC, 960));
    TASK_CHECK(!AAC960ConfigValid(3, 48000, AAC_PROFILE_LC, 960));
    TASK_CHECK(!AAC960ConfigValid(1, 24000, AAC_PROFILE_LC, 960));
    TASK_CHECK(!AAC960ConfigValid(1, 48000, AAC_PROFILE_MP, 960));
    TASK_CHECK(!AAC960ConfigValid(1, 48000, AAC_PROFILE_SSR, 960));
    TASK_CHECK(!AAC960ConfigValid(1, 48000, AAC_PROFILE_LC, 128));
    TASK_CHECK(!AAC960ConfigValid(1, 48000, AAC_PROFILE_LC, 1025));
    TASK_CHECK(!AAC960ConfigValid(1, 48000, AAC_PROFILE_LC, 0));
    TASK_CHECK(AAC960ConfigValid(1, 48000, AAC_PROFILE_LC, 1024));
    return 0;
}

static int case_geom_ex_silent_consumer(void)
{
    /* The exact AU used by checks/api_consumer.c: a minimal silent SCE
     * frame (maxSFB=0, KBD shape bit set but no bands). */
    static const unsigned char silentAu[4] = { 1, 0x18, 0x20, 7 };
    HAACDecoder d = AACInitDecoder();
    AACFrameInfo f;
    short out[2048];
    int rc, i;
    TASK_CHECK(d != 0);
    memset(&f, 0, sizeof(f));
    f.nChans = 1; f.sampRateCore = 22050; f.profile = AAC_PROFILE_LC;
    rc = AACSetRawBlockParamsEx(d, 0, &f, 960);
    TASK_CHECK(rc == 0);
    memset(out, 0x55, sizeof(out));
    rc = decodeAu(d, silentAu, sizeof(silentAu), out);
    TASK_CHECK(rc == 0);
    AACGetLastFrameInfo(d, &f);
    TASK_CHECK(f.outputSamps == 960);
    TASK_CHECK(f.nChans == 1);
    TASK_CHECK(f.sampRateCore == 22050);
    TASK_CHECK(f.profile == AAC_PROFILE_LC);
    for (i = 0; i < 960; i++) TASK_CHECK(out[i] == 0);
    TASK_CHECK(out[960] == (short)0x5555);   /* guard just past 960 */
    AACFreeDecoder(d);

    /* Same AU at 48 kHz config also decodes (raw AU has no rate field). */
    d = make960(48000, 1);
    TASK_CHECK(d != 0);
    memset(out, 0x55, sizeof(out));
    TASK_CHECK(decodeAu(d, silentAu, sizeof(silentAu), out) == 0);
    AACGetLastFrameInfo(d, &f);
    TASK_CHECK(f.outputSamps == 960);
    for (i = 0; i < 960; i++) TASK_CHECK(out[i] == 0);
    AACFreeDecoder(d);
    return 0;
}

static int case_geom_invalid_preserves_state(void)
{
    HAACDecoder d = make960(48000, 1);
    AACDecInfo *di;
    PSInfoBase *psi;
    Aac960GenFrame fr;
    signed char q[960];
    unsigned char au[4096];
    short out[2048];
    int n, rc, k;
    int snap[960];
    AACFrameInfo f;
    TASK_CHECK(d != 0);
    di = (AACDecInfo *)d; psi = psiOf(d);

    fourBinPattern(q);
    memset(&fr, 0, sizeof(fr));
    fr.rate = 48000; fr.nChans = 1; fr.winSeq = 0; fr.winShape = 0;
    fr.maxSFB = 4; fr.globalGain = 180; fr.qL = q;
    n = aac960GenBuild(au, sizeof(au), &fr);
    TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    memcpy(snap, psi->overlap[0], sizeof(snap));
    {
        int prevShape = psi->prevWinShape[0];
        /* invalid rate for 960 */
        memset(&f, 0, sizeof(f));
        f.nChans = 1; f.sampRateCore = 24000; f.profile = AAC_PROFILE_LC;
        rc = AACSetRawBlockParamsEx(d, 0, &f, 960);
        TASK_CHECK(rc < 0);
        /* bad frame length */
        f.sampRateCore = 48000;
        rc = AACSetRawBlockParamsEx(d, 0, &f, 777);
        TASK_CHECK(rc < 0);
        /* too many channels */
        f.nChans = 3;
        rc = AACSetRawBlockParamsEx(d, 0, &f, 960);
        TASK_CHECK(rc < 0);
        /* wrong profile */
        f.nChans = 1; f.profile = AAC_PROFILE_MP;
        rc = AACSetRawBlockParamsEx(d, 0, &f, 960);
        TASK_CHECK(rc < 0);
        (void)prevShape;
    }
    /* old configuration and overlap history retained */
    TASK_CHECK(di->frameSamples == 960);
    TASK_CHECK(di->nChans == 1);
    TASK_CHECK(di->sampRate == 48000);
    TASK_CHECK(di->profile == AAC_PROFILE_LC);
    TASK_CHECK(di->format == AAC_FF_RAW);
    for (k = 0; k < 960; k++) TASK_CHECK(psi->overlap[0][k] == snap[k]);
    /* still decodes with the retained config */
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    TASK_CHECK(countNonzero(out, 960) > 100);
    AACFreeDecoder(d);
    return 0;
}

static int case_geom_history_change_and_repeat(void)
{
    HAACDecoder d = make960(48000, 1);
    AACDecInfo *di = (AACDecInfo *)d;
    PSInfoBase *psi = psiOf(d);
    Aac960GenFrame fr;
    signed char q[960];
    unsigned char au[4096];
    short out[2048];
    int n, k;
    int snap[960];
    AACFrameInfo f;
    TASK_CHECK(d != 0);

    fourBinPattern(q);
    memset(&fr, 0, sizeof(fr));
    fr.rate = 48000; fr.nChans = 1; fr.winSeq = 0; fr.winShape = 0;
    fr.maxSFB = 4; fr.globalGain = 180; fr.qL = q;
    n = aac960GenBuild(au, sizeof(au), &fr);
    TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    memcpy(snap, psi->overlap[0], sizeof(snap));
    TASK_CHECK(peakAbsInt(psi->overlap[0], 960) > 0);

    /* identical Ex setup repeats: history preserved */
    memset(&f, 0, sizeof(f));
    f.nChans = 1; f.sampRateCore = 48000; f.profile = AAC_PROFILE_LC;
    TASK_CHECK(AACSetRawBlockParamsEx(d, 0, &f, 960) == 0);
    for (k = 0; k < 960; k++) TASK_CHECK(psi->overlap[0][k] == snap[k]);

    /* changed legal rate clears synthesis history */
    f.sampRateCore = 44100;
    TASK_CHECK(AACSetRawBlockParamsEx(d, 0, &f, 960) == 0);
    TASK_CHECK(di->sampRate == 44100);
    for (k = 0; k < 960; k++) TASK_CHECK(psi->overlap[0][k] == 0);
    TASK_CHECK(psi->prevWinShape[0] == 0);

    /* switch to legacy 1024 via Ex: frame length committed */
    TASK_CHECK(AACSetRawBlockParamsEx(d, 0, &f, 1024) == 0);
    TASK_CHECK(di->frameSamples == 1024);
    AACGetLastFrameInfo(d, &f);
    AACFreeDecoder(d);
    return 0;
}

static int case_geom_flush_keeps_length(void)
{
    Aac960GenFrame cyc[5]; signed char *q[5];
    short got[5 * 960], ref[5 * 960];
    unsigned char au[4096];
    HAACDecoder d;
    PSInfoBase psi;
    int f, n;
    TASK_CHECK(aac960GenContinuityCycle(cyc, q, 48000) == 5);
    d = make960(48000, 1);
    TASK_CHECK(d != 0);
    for (f = 0; f < 3; f++) {
        n = aac960GenBuild(au, sizeof(au), &cyc[f]);
        TASK_CHECK(n > 0);
        TASK_CHECK(decodeAu(d, au, n, (short *)(got + f * 960)) == 0);
    }
    TASK_CHECK(peakAbsInt(psiOf(d)->overlap[0], 960) > 0);
    TASK_CHECK(AACFlushCodec(d) == 0);
    TASK_CHECK(((AACDecInfo *)d)->frameSamples == 960);
    TASK_CHECK(peakAbsInt(psiOf(d)->overlap[0], 960) == 0);

    /* restart from frame 0 after flush matches a fresh reference run */
    for (f = 0; f < 5; f++) {
        n = aac960GenBuild(au, sizeof(au), &cyc[f]);
        TASK_CHECK(n > 0);
        TASK_CHECK(decodeAu(d, au, n, got + f * 960) == 0);
    }
    aac960RefRenderMono(cyc, 5, ref);
    TASK_CHECK(aac960RefMaxDiff(got, ref, 5, 1) <= 8);
    AACFreeDecoder(d);
    return 0;
}

static int case_geom_legacy_1024_parity(void)
{
    static const unsigned char silentAu[4] = { 1, 0x18, 0x20, 7 };
    signed char q[960];
    unsigned char au[256];
    HAACDecoder dOld, dEx;
    AACFrameInfo f;
    short o1[4096], o2[4096];
    int n, i, k;
    fourBinPattern(q);
    n = aac960GenBuild1024Tone(au, sizeof(au), q, 180);
    TASK_CHECK(n > 0);

    /* canonical silent 1024 start check on the old API, four frames */
    dOld = AACInitDecoder();
    TASK_CHECK(dOld != 0);
    memset(&f, 0, sizeof(f));
    f.nChans = 1; f.sampRateCore = 22050; f.profile = AAC_PROFILE_LC;
    TASK_CHECK(AACSetRawBlockParams(dOld, 0, &f) == 0);
    for (k = 0; k < 4; k++) {
        unsigned char *p = (unsigned char *)silentAu;
        int left = sizeof(silentAu);
        memset(o1, 0x55, sizeof(o1));
        TASK_CHECK(AACDecode(dOld, &p, &left, o1) == 0);
        TASK_CHECK(left == 0);
        AACGetLastFrameInfo(dOld, &f);
        TASK_CHECK(f.outputSamps == 1024);
        for (i = 0; i < 1024; i++) TASK_CHECK(o1[i] == 0);
        TASK_CHECK(o1[1024] == (short)0x5555);
    }
    AACFreeDecoder(dOld);

    /* non-silent 1024 frame: old API vs Ex(1024) must be sample-identical */
    dOld = AACInitDecoder(); dEx = AACInitDecoder();
    TASK_CHECK(dOld && dEx);
    memset(&f, 0, sizeof(f));
    f.nChans = 1; f.sampRateCore = 22050; f.profile = AAC_PROFILE_LC;
    TASK_CHECK(AACSetRawBlockParams(dOld, 0, &f) == 0);
    TASK_CHECK(AACSetRawBlockParamsEx(dEx, 0, &f, 1024) == 0);
    TASK_CHECK(decodeAu(dOld, au, n, o1) == 0);
    TASK_CHECK(decodeAu(dEx, au, n, o2) == 0);
    AACGetLastFrameInfo(dOld, &f); TASK_CHECK(f.outputSamps == 1024);
    TASK_CHECK(countNonzero(o1, 1024) > 100);
    for (i = 0; i < 1024; i++) TASK_CHECK(o1[i] == o2[i]);
    AACFreeDecoder(dOld); AACFreeDecoder(dEx);
    return 0;
}

static int case_geom_adts_keeps_1024(void)
{
    /* 7-byte ADTS header (LC, 22050 Hz, mono, no CRC, frameLength=11)
     * wrapping the same minimal silent raw block used by the baseline. */
    static const unsigned char adts[11] = {
        0xff, 0xf9, 0x5c, 0x40, 0x01, 0x7f, 0xfc,
        0x01, 0x18, 0x20, 0x07
    };
    HAACDecoder d = AACInitDecoder();   /* no raw setup: auto-detect ADTS */
    AACFrameInfo f;
    short out[4096];
    unsigned char *p;
    int left, i;
    TASK_CHECK(d != 0);
    memset(out, 0x55, sizeof(out));
    p = (unsigned char *)adts;
    left = (int)sizeof(adts);
    TASK_CHECK(AACDecode(d, &p, &left, out) == 0);
    TASK_CHECK(left == 0);
    AACGetLastFrameInfo(d, &f);
    TASK_CHECK(f.nChans == 1);
    TASK_CHECK(f.sampRateCore == 22050);
    TASK_CHECK(f.profile == AAC_PROFILE_LC);
    TASK_CHECK(f.outputSamps == 1024);   /* ADTS never inherits raw-960 */
    TASK_CHECK(((AACDecInfo *)d)->frameSamples != 960);
    for (i = 0; i < 1024; i++) TASK_CHECK(out[i] == 0);
    TASK_CHECK(out[1024] == (short)0x5555);
    AACFreeDecoder(d);
    return 0;
}

static int case_geom_rate_channel_matrix(void)
{
    static const int rates[4] = { 22050, 32000, 44100, 48000 };
    int ri, ch;
    signed char q[960];
    fourBinPattern(q);
    for (ri = 0; ri < 4; ri++) {
        for (ch = 1; ch <= 2; ch++) {
            Aac960GenFrame fr;
            unsigned char au[4096];
            short out[4096];
            HAACDecoder d = make960(rates[ri], ch);
            AACFrameInfo fi;
            int n;
            TASK_CHECK(d != 0);
            memset(&fr, 0, sizeof(fr));
            fr.rate = rates[ri]; fr.nChans = ch;
            fr.winSeq = 0; fr.winShape = 0; fr.maxSFB = 4;
            fr.globalGain = 180; fr.qL = q; fr.qR = q;
            n = aac960GenBuild(au, sizeof(au), &fr);
            TASK_CHECK(n > 0);
            TASK_CHECK(decodeAu(d, au, n, out) == 0);
            AACGetLastFrameInfo(d, &fi);
            TASK_CHECK(fi.nChans == ch);
            TASK_CHECK(fi.sampRateCore == rates[ri]);
            TASK_CHECK(fi.outputSamps == ch * 960);
            TASK_CHECK(countNonzero(out, ch * 960) > 50);
            AACFreeDecoder(d);
        }
    }
    return 0;
}

/* ----------------------------- spectrum group ----------------------------- */

static int case_spec_long_reference_le8(void)
{
    Aac960GenFrame fr;
    signed char q[960];
    short got[960], ref[960];
    int md;
    fourBinPattern(q);   /* validated gg=180 pattern: MAXDIFF was 1 in scratch */
    memset(&fr, 0, sizeof(fr));
    fr.rate = 48000; fr.nChans = 1; fr.winSeq = 0; fr.winShape = 0;
    fr.maxSFB = 4; fr.globalGain = 180; fr.qL = q;
    TASK_CHECK(oneFrameRefDiff(&fr, 1, got, ref, 1) == 0);
    md = aac960RefMaxDiff(got, ref, 1, 1);
    printf("  long sin gg180 maxdiff=%d peak=%d\n", md, peakAbs(got, 960));
    TASK_CHECK(md <= 8);
    TASK_CHECK(peakAbs(got, 960) > 1000);
    TASK_CHECK(peakAbs(got, 960) < 32767);
    return 0;
}

static int case_spec_multiband_kbd_reference(void)
{
    Aac960GenFrame cyc[5]; signed char *q[5];
    short got[960], ref[960];
    int which[2] = { 0, 4 };   /* f0 sin multi-band, f4 KBD long */
    int t;
    TASK_CHECK(aac960GenContinuityCycle(cyc, q, 48000) == 5);
    for (t = 0; t < 2; t++) {
        int f = which[t];
        int md;
        TASK_CHECK(oneFrameRefDiff(&cyc[f], 1, got, ref, 1) == 0);
        md = aac960RefMaxDiff(got, ref, 1, 1);
        printf("  cycle frame %d seq=%d shape=%d maxdiff=%d peak=%d\n",
               f, cyc[f].winSeq, cyc[f].winShape, md, peakAbs(got, 960));
        TASK_CHECK(md <= 8);
        TASK_CHECK(countNonzero(got, 960) > 500);
    }
    return 0;
}

static int case_spec_short_grouping_reference(void)
{
    static const unsigned groups[3] = { 0x00, 0x40, 0x60 };
    int gi;
    for (gi = 0; gi < 3; gi++) {
        Aac960GenFrame fr;
        signed char q[960];
        short got[960], ref[960];
        int md;
        aac960GenTonePattern(q, 2, 7 + gi);
        memset(&fr, 0, sizeof(fr));
        fr.rate = 48000; fr.nChans = 1; fr.winSeq = 2; fr.winShape = 0;
        fr.maxSFB = 8; fr.sfGroup = groups[gi]; fr.globalGain = 168;
        fr.qL = q;
        TASK_CHECK(oneFrameRefDiff(&fr, 1, got, ref, 1) == 0);
        md = aac960RefMaxDiff(got, ref, 1, 1);
        printf("  short sfGroup=0x%02x maxdiff=%d peak=%d\n", groups[gi], md, peakAbs(got, 960));
        TASK_CHECK(md <= 8);
        /* A fresh short frame carries an empty long-history prefix (first
         * K=420 samples are zero); the 540-sample short-block region is live. */
        TASK_CHECK(countNonzero(got + 420, 540) > 350);
    }
    /* KBD short too */
    {
        Aac960GenFrame fr; signed char q[960]; short got[960], ref[960]; int md;
        aac960GenTonePattern(q, 2, 21);
        memset(&fr, 0, sizeof(fr));
        fr.rate = 44100; fr.nChans = 1; fr.winSeq = 2; fr.winShape = 1;
        fr.maxSFB = 8; fr.sfGroup = 0; fr.globalGain = 168; fr.qL = q;
        TASK_CHECK(oneFrameRefDiff(&fr, 1, got, ref, 1) == 0);
        md = aac960RefMaxDiff(got, ref, 1, 1);
        printf("  short KBD 44.1k maxdiff=%d\n", md);
        TASK_CHECK(md <= 8);
        TASK_CHECK(countNonzero(got + 420, 540) > 350);
    }
    return 0;
}

static int case_spec_spectrum_present_internals(void)
{
    Aac960GenFrame fr;
    signed char q[960];
    unsigned char au[4096];
    short out[2048];
    HAACDecoder d = make960(48000, 1);
    PSInfoBase *psi;
    int n;
    TASK_CHECK(d != 0);
    fourBinPattern(q);
    memset(&fr, 0, sizeof(fr));
    fr.rate = 48000; fr.nChans = 1; fr.winSeq = 0; fr.winShape = 0;
    fr.maxSFB = 4; fr.globalGain = 180; fr.qL = q;
    n = aac960GenBuild(au, sizeof(au), &fr);
    TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    psi = psiOf(d);
    /* after synthesis coef holds the inverse-transform output; it must be
     * non-zero, proving the parsed spectrum reached the transform */
    TASK_CHECK(countNonzero(psi->coef[0], 960) > 500);
    TASK_CHECK(countNonzero(out, 960) > 100);
    AACFreeDecoder(d);
    return 0;
}

static int case_spec_tns_bands(void)
{
    signed char qfull[960];
    unsigned char au[4096], au0[4096];
    short tnsOut[2048], plainOut[2048];
    AACFrameInfo fi;
    HAACDecoder dT, dP;
    int nT, nP, i, differ = 0;

    fullPattern(qfull, 5);

    /* long TNS, broad low/mid region (preset 0) and high-band (preset 1) */
    {
        Aac960GenFrame f;
        memset(&f, 0, sizeof(f));
        f.rate = 48000; f.nChans = 1; f.winSeq = 0; f.winShape = 0;
        f.maxSFB = 49; f.globalGain = 168; f.qL = qfull;
        f.tns = 1; f.tnsPreset = 0;
        dT = make960(48000, 1); TASK_CHECK(dT != 0);
        nT = aac960GenBuild(au, sizeof(au), &f); TASK_CHECK(nT > 0);
        TASK_CHECK(decodeAu(dT, au, nT, tnsOut) == 0);
        AACGetLastFrameInfo(dT, &fi); TASK_CHECK(fi.tnsUsed == 1);
        AACFreeDecoder(dT);

        f.tns = 0;
        dP = make960(48000, 1); TASK_CHECK(dP != 0);
        nP = aac960GenBuild(au0, sizeof(au0), &f); TASK_CHECK(nP > 0);
        TASK_CHECK(decodeAu(dP, au0, nP, plainOut) == 0);
        AACFreeDecoder(dP);
        for (i = 0; i < 960; i++) if (tnsOut[i] != plainOut[i]) differ++;
        printf("  long TNS broad: differing PCM samples vs no-TNS = %d\n", differ);
        TASK_CHECK(differ > 50);
    }
    {
        Aac960GenFrame f;
        memset(&f, 0, sizeof(f));
        f.rate = 48000; f.nChans = 1; f.winSeq = 0; f.winShape = 1;
        f.maxSFB = 49; f.globalGain = 168; f.qL = qfull;
        f.tns = 1; f.tnsPreset = 1;
        dT = make960(48000, 1); TASK_CHECK(dT != 0);
        nT = aac960GenBuild(au, sizeof(au), &f); TASK_CHECK(nT > 0);
        TASK_CHECK(decodeAu(dT, au, nT, tnsOut) == 0);
        AACGetLastFrameInfo(dT, &fi); TASK_CHECK(fi.tnsUsed == 1);
        TASK_CHECK(countNonzero(tnsOut, 960) > 500);
        AACFreeDecoder(dT);
    }
    /* short-block TNS on all eight windows */
    {
        Aac960GenFrame f;
        memset(&f, 0, sizeof(f));
        f.rate = 44100; f.nChans = 1; f.winSeq = 2; f.winShape = 0;
        f.maxSFB = 14; f.sfGroup = 0; f.globalGain = 168; f.qL = qfull;
        f.tns = 1; f.tnsPreset = 2;
        dT = make960(44100, 1); TASK_CHECK(dT != 0);
        nT = aac960GenBuild(au, sizeof(au), &f); TASK_CHECK(nT > 0);
        TASK_CHECK(decodeAu(dT, au, nT, tnsOut) == 0);
        AACGetLastFrameInfo(dT, &fi); TASK_CHECK(fi.tnsUsed == 1);
        TASK_CHECK(countNonzero(tnsOut + 420, 540) > 300);
        AACFreeDecoder(dT);
    }
    return 0;
}

static int case_spec_pns(void)
{
    static unsigned char cb[6] = { 1, 1, 1, 1, 1, 13 };
    signed char q[960];
    Aac960GenFrame fr;
    unsigned char au[4096];
    short out[2048];
    HAACDecoder d = make960(48000, 1);
    AACFrameInfo fi;
    int n;
    TASK_CHECK(d != 0);
    fourBinPattern(q);
    memset(&fr, 0, sizeof(fr));
    fr.rate = 48000; fr.nChans = 1; fr.winSeq = 0; fr.winShape = 0;
    fr.maxSFB = 6; fr.globalGain = 180; fr.cbL = cb;
    fr.pnsEnergy9 = 346;   /* decoded noise energy nrg == globalGain */
    fr.qL = q;
    n = aac960GenBuild(au, sizeof(au), &fr);
    TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    AACGetLastFrameInfo(d, &fi);
    TASK_CHECK(fi.pnsUsed == 1);
    TASK_CHECK(psiOf(d)->pnsUsed[0] == 1);
    TASK_CHECK(countNonzero(out, 960) > 500);
    printf("  PNS frame peak=%d\n", peakAbs(out, 960));
    AACFreeDecoder(d);
    return 0;
}

/* CB1-safe dense pattern in the first 36 coefficients (bands 0..7 of the
 * 48k long table), varying with seed so stereo L/R spectra are distinct. */
static void stereoLowPattern(signed char *q, int seed)
{
    int k;
    memset(q, 0, 960);
    for (k = 0; k < 36; k += 4) {
        int v = ((k / 4 + seed) & 1) ? 1 : -1;
        q[k] = (signed char)v;
        if (((k / 4 + seed) & 3) == 2)
            q[k + 1] = (signed char)(-v);
    }
    q[0] = (seed & 1) ? 1 : -1;
}

static int case_spec_stereo_tools(void)
{
    static unsigned char msMask[1] = { 0xff };
    static unsigned char cbIsR[8] = { 1, 1, 1, 1, 1, 1, 1, 14 };
    signed char qL[960], qR[960];
    Aac960GenFrame fr;
    unsigned char au[4096];
    short out[4096];
    HAACDecoder d;
    AACFrameInfo fi;
    int n, i, lnz, rnz;

    /* Mid-side stereo with an explicit all-ones mask on 8 bands and
     * distinct L/R spectra so both M and S are non-silent. */
    stereoLowPattern(qL, 0); stereoLowPattern(qR, 1);
    d = make960(48000, 2); TASK_CHECK(d != 0);
    memset(&fr, 0, sizeof(fr));
    fr.rate = 48000; fr.nChans = 2; fr.winSeq = 0; fr.winShape = 0;
    fr.maxSFB = 8; fr.globalGain = 168;
    fr.msMaskPresent = 1; fr.msMaskBits = msMask;
    fr.qL = qL; fr.qR = qR;
    n = aac960GenBuild(au, sizeof(au), &fr); TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    AACGetLastFrameInfo(d, &fi);
    TASK_CHECK(fi.nChans == 2); TASK_CHECK(fi.outputSamps == 1920);
    lnz = rnz = 0;
    for (i = 0; i < 960; i++) { if (out[2 * i]) lnz++; if (out[2 * i + 1]) rnz++; }
    printf("  MS explicit-mask Lnz=%d Rnz=%d\n", lnz, rnz);
    TASK_CHECK(lnz > 400 && rnz > 400);
    TASK_CHECK(psiOf(d)->msMaskPresent == 1);
    AACFreeDecoder(d);

    /* msMaskPresent == 2 (all bands MS, no mask bits), KBD shape */
    stereoLowPattern(qL, 2); stereoLowPattern(qR, 3);
    d = make960(44100, 2); TASK_CHECK(d != 0);
    memset(&fr, 0, sizeof(fr));
    fr.rate = 44100; fr.nChans = 2; fr.winSeq = 0; fr.winShape = 1;
    fr.maxSFB = 8; fr.globalGain = 168; fr.msMaskPresent = 2;
    fr.qL = qL; fr.qR = qR;
    n = aac960GenBuild(au, sizeof(au), &fr); TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    AACGetLastFrameInfo(d, &fi); TASK_CHECK(fi.outputSamps == 1920);
    lnz = rnz = 0;
    for (i = 0; i < 960; i++) { if (out[2*i]) lnz++; if (out[2*i+1]) rnz++; }
    printf("  MS all-mask KBD Lnz=%d Rnz=%d\n", lnz, rnz);
    TASK_CHECK(lnz > 400 && rnz > 400);
    AACFreeDecoder(d);

    /* Intensity stereo: right channel band 7 is codebook 14 */
    memset(qL, 0, sizeof(qL));
    qL[0] = 1; qL[4] = 1; qL[8] = -1; qL[12] = 1;
    qL[32] = 1;                 /* band 7 (coef 32..35) */
    d = make960(48000, 2); TASK_CHECK(d != 0);
    memset(&fr, 0, sizeof(fr));
    fr.rate = 48000; fr.nChans = 2; fr.winSeq = 0; fr.winShape = 0;
    fr.maxSFB = 8; fr.globalGain = 168;
    fr.cbR = cbIsR; fr.isDelta = -2; fr.qL = qL;
    n = aac960GenBuild(au, sizeof(au), &fr); TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    AACGetLastFrameInfo(d, &fi); TASK_CHECK(fi.outputSamps == 1920);
    TASK_CHECK(psiOf(d)->intensityUsed[1] == 1);
    lnz = rnz = 0;
    for (i = 0; i < 960; i++) { if (out[2*i]) lnz++; if (out[2*i+1]) rnz++; }
    TASK_CHECK(lnz > 100 && rnz > 100);
    printf("  MS/IS stereo Lnz=%d Rnz=%d\n", lnz, rnz);
    AACFreeDecoder(d);
    return 0;
}

static int case_spec_saturation(void)
{
    Aac960GenFrame fr;
    signed char q[960];
    unsigned char au[4096];
    short out[2048];
    HAACDecoder d = make960(48000, 1);
    int n, i, hasPos = 0, hasNeg = 0, peak;
    TASK_CHECK(d != 0);
    fourBinPattern(q);
    memset(&fr, 0, sizeof(fr));
    fr.rate = 48000; fr.nChans = 1; fr.winSeq = 0; fr.winShape = 0;
    fr.maxSFB = 4; fr.globalGain = 220;   /* drives dequant/IMDCT to rails */
    fr.qL = q;
    n = aac960GenBuild(au, sizeof(au), &fr);
    TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, out) == 0);
    for (i = 0; i < 960; i++) {
        if (out[i] == 32767) hasPos = 1;
        if (out[i] == -32768) hasNeg = 1;
    }
    peak = peakAbs(out, 960);
    printf("  high-amplitude peak=%d rails pos=%d neg=%d\n", peak, hasPos, hasNeg);
    TASK_CHECK(peak >= 32767);
    TASK_CHECK(hasPos || hasNeg);
    /* no wraparound: every sample is a valid short and the bulk is loud */
    TASK_CHECK(countNonzero(out, 960) > 500);
    AACFreeDecoder(d);
    return 0;
}

/* ----------------------------- continuity group --------------------------- */

static int case_cont_cycle_mono_reference(void)
{
    Aac960GenFrame cyc[5]; signed char *q[5];
    short got[5 * 960], ref[5 * 960];
    unsigned char au[4096];
    HAACDecoder d = make960(48000, 1);
    int f, n, worst = 0;
    TASK_CHECK(d != 0);
    TASK_CHECK(aac960GenContinuityCycle(cyc, q, 48000) == 5);
    for (f = 0; f < 5; f++) {
        AACFrameInfo fi;
        n = aac960GenBuild(au, sizeof(au), &cyc[f]);
        TASK_CHECK(n > 0);
        TASK_CHECK(decodeAu(d, au, n, got + f * 960) == 0);
        AACGetLastFrameInfo(d, &fi);
        TASK_CHECK(fi.outputSamps == 960);
        TASK_CHECK(countNonzero(got + f * 960, 960) > 500);
    }
    aac960RefRenderMono(cyc, 5, ref);
    for (f = 0; f < 5; f++) {
        int md = 0, i;
        for (i = 0; i < 960; i++) {
            int dd = abs((int)got[f*960+i] - (int)ref[f*960+i]);
            if (dd > md) md = dd;
        }
        printf("  cycle f%d seq=%d shape=%d maxdiff=%d peak=%d\n",
               f, cyc[f].winSeq, cyc[f].winShape, md, peakAbs(got + f*960, 960));
        if (md > worst) worst = md;
        TASK_CHECK(md <= 8);
    }
    TASK_CHECK(worst <= 8);
    AACFreeDecoder(d);
    return 0;
}

static int case_cont_cycle_stereo_reference(void)
{
    static Aac960GenFrame sf[5];
    static signed char qL[5][960], qR[5][960];
    static short got[5 * 2 * 960], ref[5 * 2 * 960];
    unsigned char au[4096];
    static const int seq[5] = { 0, 1, 2, 3, 0 };
    static const int shape[5] = { 0, 0, 0, 0, 1 };
    HAACDecoder d = make960(48000, 2);
    int f, n, worst = 0;
    TASK_CHECK(d != 0);
    for (f = 0; f < 5; f++) {
        aac960GenTonePattern(qL[f], seq[f], 200 + f);
        aac960GenTonePattern(qR[f], seq[f], 300 + f);
        memset(&sf[f], 0, sizeof(sf[f]));
        sf[f].rate = 48000; sf[f].nChans = 2;
        sf[f].winSeq = seq[f]; sf[f].winShape = shape[f];
        sf[f].maxSFB = (seq[f] == 2) ? 8 : 16;
        sf[f].sfGroup = 0; sf[f].globalGain = 168;
        sf[f].qL = qL[f]; sf[f].qR = qR[f];
    }
    for (f = 0; f < 5; f++) {
        AACFrameInfo fi;
        n = aac960GenBuild(au, sizeof(au), &sf[f]);
        TASK_CHECK(n > 0);
        TASK_CHECK(decodeAu(d, au, n, got + f * 2 * 960) == 0);
        AACGetLastFrameInfo(d, &fi);
        TASK_CHECK(fi.outputSamps == 2 * 960);
    }
    aac960RefRenderStereo(sf, 5, ref);
    worst = aac960RefMaxDiff(got, ref, 5, 2);
    printf("  stereo cycle overall maxdiff=%d\n", worst);
    TASK_CHECK(worst <= 8);
    AACFreeDecoder(d);
    return 0;
}

static int case_cont_two_handles_interleaved(void)
{
    Aac960GenFrame cyc[5]; signed char *q[5];
    unsigned char au960[4096];
    static const unsigned char silent1024[4] = { 1, 0x18, 0x20, 7 };
    HAACDecoder d960, d1024;
    AACFrameInfo f;
    short out960[2048], out1024[4096];
    short refCycle[5 * 960];
    int k, n;
    TASK_CHECK(aac960GenContinuityCycle(cyc, q, 48000) == 5);
    aac960RefRenderMono(cyc, 5, refCycle);

    d960 = make960(48000, 1); TASK_CHECK(d960 != 0);
    d1024 = AACInitDecoder(); TASK_CHECK(d1024 != 0);
    memset(&f, 0, sizeof(f));
    f.nChans = 1; f.sampRateCore = 22050; f.profile = AAC_PROFILE_LC;
    TASK_CHECK(AACSetRawBlockParams(d1024, 0, &f) == 0);

    for (k = 0; k < 5; k++) {
        int md, i;
        unsigned char *p1024 = (unsigned char *)silent1024;
        int left1024 = sizeof(silent1024);
        n = aac960GenBuild(au960, sizeof(au960), &cyc[k]);
        TASK_CHECK(n > 0);
        /* interleave: one 960 frame on handle A ... */
        TASK_CHECK(decodeAu(d960, au960, n, out960) == 0);
        md = 0;
        for (i = 0; i < 960; i++) {
            int dd = abs((int)out960[i] - (int)refCycle[k * 960 + i]);
            if (dd > md) md = dd;
        }
        TASK_CHECK(md <= 8);
        /* ... then one legacy 1024 silent frame on handle B */
        memset(out1024, 0x55, sizeof(out1024));
        TASK_CHECK(AACDecode(d1024, &p1024, &left1024, out1024) == 0);
        TASK_CHECK(left1024 == 0);
        AACGetLastFrameInfo(d1024, &f);
        TASK_CHECK(f.outputSamps == 1024);
        for (i = 0; i < 1024; i++) TASK_CHECK(out1024[i] == 0);
        TASK_CHECK(out1024[1024] == (short)0x5555);
    }
    AACFreeDecoder(d960); AACFreeDecoder(d1024);
    return 0;
}

static int case_cont_flush_restart(void)
{
    Aac960GenFrame cyc[5]; signed char *q[5];
    short got[5 * 960], ref[5 * 960];
    unsigned char au[4096];
    HAACDecoder d = make960(48000, 1);
    int f, n;
    TASK_CHECK(d != 0);
    TASK_CHECK(aac960GenContinuityCycle(cyc, q, 48000) == 5);
    for (f = 0; f < 3; f++) {
        n = aac960GenBuild(au, sizeof(au), &cyc[f]);
        TASK_CHECK(decodeAu(d, au, n, got + f * 960) == 0);
    }
    TASK_CHECK(AACFlushCodec(d) == 0);
    TASK_CHECK(((AACDecInfo *)d)->frameSamples == 960);
    for (f = 0; f < 5; f++) {
        n = aac960GenBuild(au, sizeof(au), &cyc[f]);
        TASK_CHECK(n > 0);
        TASK_CHECK(decodeAu(d, au, n, got + f * 960) == 0);
    }
    aac960RefRenderMono(cyc, 5, ref);
    TASK_CHECK(aac960RefMaxDiff(got, ref, 5, 1) <= 8);
    AACFreeDecoder(d);
    return 0;
}

static int case_cont_repeated_frame_tail(void)
{
    Aac960GenFrame one;
    Aac960GenFrame two[2];
    signed char q[960];
    unsigned char au[4096];
    short g0[960], g1[960], ref[2 * 960];
    HAACDecoder d = make960(48000, 1);
    int n, i, diffSamples = 0, md;
    TASK_CHECK(d != 0);
    fourBinPattern(q);
    memset(&one, 0, sizeof(one));
    one.rate = 48000; one.nChans = 1; one.winSeq = 0; one.winShape = 0;
    one.maxSFB = 4; one.globalGain = 168; one.qL = q;
    n = aac960GenBuild(au, sizeof(au), &one);
    TASK_CHECK(n > 0);
    TASK_CHECK(decodeAu(d, au, n, g0) == 0);
    TASK_CHECK(decodeAu(d, au, n, g1) == 0);
    for (i = 0; i < 960; i++) if (g0[i] != g1[i]) diffSamples++;
    printf("  repeated frame differing samples (overlap tail) = %d\n", diffSamples);
    TASK_CHECK(diffSamples > 200);   /* cross-frame overlap changes frame 2 */
    two[0] = one; two[1] = one;
    aac960RefRenderMono(two, 2, ref);
    md = 0;
    for (i = 0; i < 960; i++) {
        int d0 = abs((int)g0[i] - (int)ref[i]);
        int d1 = abs((int)g1[i] - (int)ref[960 + i]);
        if (d0 > md) md = d0;
        if (d1 > md) md = d1;
    }
    TASK_CHECK(md <= 8);
    AACFreeDecoder(d);
    return 0;
}

/* ------------------------------ registration ----------------------------- */

const struct task_case task_cases[] = {
    { "geometry",   "geom_tables_and_validation",        case_geom_tables },
    { "geometry",   "geom_ex_silent_consumer_960",       case_geom_ex_silent_consumer },
    { "geometry",   "geom_invalid_preserves_config",     case_geom_invalid_preserves_state },
    { "geometry",   "geom_history_change_and_repeat",    case_geom_history_change_and_repeat },
    { "geometry",   "geom_flush_keeps_frame_length",     case_geom_flush_keeps_length },
    { "geometry",   "geom_legacy_1024_parity",           case_geom_legacy_1024_parity },
    { "geometry",   "geom_adts_keeps_1024",              case_geom_adts_keeps_1024 },
    { "geometry",   "geom_rate_channel_matrix",          case_geom_rate_channel_matrix },

    { "spectrum",   "spec_long_reference_le8",          case_spec_long_reference_le8 },
    { "spectrum",   "spec_multiband_kbd_reference",      case_spec_multiband_kbd_reference },
    { "spectrum",   "spec_short_grouping_reference",    case_spec_short_grouping_reference },
    { "spectrum",   "spec_spectrum_reaches_transform",   case_spec_spectrum_present_internals },
    { "spectrum",   "spec_tns_different_bands",         case_spec_tns_bands },
    { "spectrum",   "spec_pns_traversal",                case_spec_pns },
    { "spectrum",   "spec_ms_and_intensity_stereo",     case_spec_stereo_tools },
    { "spectrum",   "spec_high_amplitude_saturation",   case_spec_saturation },

    { "continuity", "cont_transition_cycle_mono",       case_cont_cycle_mono_reference },
    { "continuity", "cont_transition_cycle_stereo",     case_cont_cycle_stereo_reference },
    { "continuity", "cont_two_handles_interleaved",      case_cont_two_handles_interleaved },
    { "continuity", "cont_flush_restart",                case_cont_flush_restart },
    { "continuity", "cont_repeated_frame_tail",         case_cont_repeated_frame_tail },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
