/*
** cce_decode.c - CCE (Coupling Channel Element) decode tests for FAAD2.
**
** Registered through task_support/check.h's task_cases / task_case_count
** with the three driver groups: gain, order, history.  This file has no
** main(); task_support/driver.c provides it.  The bitstream generator and
** decoder harness live in tests/cce_gen.c and tests/cce_harness.c and are
** #included here.
**
** Reference method: the CCE spectral payload is also encoded as a plain
** independent SCE stream and decoded with the same library; the expected
** target PCM is the ordinary-only output plus the same gain formula applied
** to the reference CCE PCM.  Float outputs are compared sample by sample
** with tolerance 2e-5*(1+|expected|); 16-bit outputs are compared against
** the same clamping + lrintf conversion of the accumulated reference.
*/

#include "task_support/check.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* CCE-specific frame error codes returned by libfaad; keep in sync with
 * CCE_ERR_* in libfaad/cce.h (the test is built with the fixed run.sh
 * command and stays on the public NeAACDec API). */
#define CCE_ERR_UNSUPPORTED   35
#define CCE_ERR_TARGET        36
#define CCE_ERR_DUP_AUDIO     37
#define CCE_ERR_DUP_CCE_TAG   38
#define CCE_ERR_TOO_MANY_CCE  39

#include "cce_gen.c"
#include "cce_harness.c"

/* ------------------------------------------------------------------ */
/* small construction helpers                                          */
/* ------------------------------------------------------------------ */

static cce_ics_cfg cfg_long(int gain, int tns)
{
    cce_ics_cfg c;
    memset(&c, 0, sizeof(c));
    c.wseq = 0; /* ONLY_LONG_SEQUENCE */
    c.shape = 0; /* sine window */
    c.gain = (unsigned char)gain;
    c.tns = (unsigned char)tns;
    c.tns_len = 41; /* num_swb_1024_window[4] (44.1 kHz, long) */
    c.sf_d = 0;
    return c;
}

/* long -> LONG_START -> eight short -> LONG_STOP -> long pattern */
static cce_ics_cfg cfg_window_seq(int f, int gain)
{
    static const unsigned char seq[12] = {0, 0, 0, 0, 1, 2, 2, 2, 2, 3, 0, 0};
    cce_ics_cfg c = cfg_long(gain, (f == 2 || f == 10) ? 1 : 0);
    c.wseq = seq[f % 12];
    return c;
}

static size_t asc_mono_441(unsigned char *asc)
{
    return cce_asc_simple(asc, 4 /* 44.1 kHz */, 1);
}

static size_t asc_stereo_48k(unsigned char *asc)
{
    return cce_asc_simple(asc, 3 /* 48 kHz */, 2);
}

static size_t asc_stereo_441(unsigned char *asc)
{
    return cce_asc_simple(asc, 4, 2);
}

/* PCE layout: front SCE tag0 + front CPE tag0 (3 output channels). */
static size_t asc_pce_sce0_cpe0_441(unsigned char *asc)
{
    cce_pce_cfg p;
    memset(&p, 0, sizeof(p));
    p.n_front = 2;
    p.front[0].is_cpe = 0;
    p.front[0].tag = 0;
    p.front[1].is_cpe = 1;
    p.front[1].tag = 0;
    return cce_asc_pce(asc, 4, &p);
}

/* PCE layout with non-zero tags: front SCE tag2 + front CPE tag5 (3 ch). */
static size_t asc_pce_tags_2_5_441(unsigned char *asc)
{
    cce_pce_cfg p;
    memset(&p, 0, sizeof(p));
    p.n_front = 2;
    p.front[0].is_cpe = 0;
    p.front[0].tag = 2;
    p.front[1].is_cpe = 1;
    p.front[1].tag = 5;
    return cce_asc_pce(asc, 4, &p);
}

/* PCE layout: four front CPEs tags 0..3 (8 output channels). */
static size_t asc_pce_4cpe_441(unsigned char *asc)
{
    cce_pce_cfg p;
    int i;
    memset(&p, 0, sizeof(p));
    p.n_front = 4;
    for (i = 0; i < 4; i++)
    {
        p.front[i].is_cpe = 1;
        p.front[i].tag = (unsigned char)i;
    }
    return cce_asc_pce(asc, 4, &p);
}

/* Decode a whole stream on a fresh decoder and check the inherited
 * conventions: no error, fixed channel count/rate, exact consumed bytes and
 * first-frame suppression (samples == 0 on AU 0, ch*1024 afterwards). */
static int decode_all(cce_dec *d, const unsigned char *asc, size_t ascn,
                      cce_stream *s, unsigned char expect_ch,
                      unsigned long expect_rate, unsigned char fmt)
{
    int f;
    if (cce_dec_open(d, asc, ascn, fmt) != 0)
        return 1;
    TASK_CHECK(d->asc_ch == expect_ch);
    TASK_CHECK(d->rate == expect_rate);
    for (f = 0; f < s->n; f++)
    {
        int rc = cce_dec_feed(d, s->au[f].b, s->au[f].n);
        TASK_CHECK(rc == 0);
        TASK_CHECK(d->info[f].error == 0);
        TASK_CHECK(d->info[f].channels == expect_ch);
        TASK_CHECK(d->info[f].samplerate == expect_rate);
        TASK_CHECK(d->info[f].bytesconsumed == (unsigned long)s->au[f].n);
        if (f == 0)
            TASK_CHECK(d->info[f].samples == 0);
        else
            TASK_CHECK(d->info[f].samples == (unsigned long)expect_ch * 1024UL);
    }
    return 0;
}

/* Decode the same stream through NeAACDecDecode2 into a caller buffer and
 * require bit-identical float output to the NeAACDecDecode capture. */
static int check_decode2_equals(const unsigned char *asc, size_t ascn,
                                cce_stream *s, const cce_dec *ref)
{
    cce_dec d2;
    float ext[CCE_H_MAX_CH * 1024];
    int f;

    if (cce_dec_open(&d2, asc, ascn, FAAD_FMT_FLOAT) != 0)
        return 1;
    for (f = 0; f < s->n; f++)
    {
        NeAACDecFrameInfo inf;
        int rc = cce_dec_feed2_float(&d2, s->au[f].b, s->au[f].n, ext,
                                    CCE_H_MAX_CH * 1024, &inf);
        unsigned ch = inf.channels;
        unsigned i;
        TASK_CHECK(rc == 0);
        TASK_CHECK(inf.error == 0);
        TASK_CHECK(inf.channels == ref->fch[f]);
        for (i = 0; i < ch * 1024; i++)
            TASK_CHECK(ext[i] == ref->f[f][i]);
    }
    cce_dec_close(&d2);
    return 0;
}

/* One gain-weighted reference term for an output channel comparison. */
typedef struct
{
    const cce_dec *ref;
    double gain;
} mix_term;

/* Compare one interleaved output channel of frame fr against the ordinary
 * reference channel plus the sum of CCE reference PCMs times gains. */
#define CCE_MIX_CHECK(FR, OC, GOT, ORD, TERMS, NT)                          \
    do {                                                                     \
        int cci_;                                                            \
        for (cci_ = 0; cci_ < 1024; cci_++)                                  \
        {                                                                    \
            double expv_ = (double)cce_fsample((ORD), (FR), (OC), cci_);     \
            double gotv_ = (double)cce_fsample((GOT), (FR), (OC), cci_);      \
            int tii_;                                                        \
            for (tii_ = 0; tii_ < (NT); tii_++)                              \
                expv_ += (TERMS)[tii_].gain *                               \
                         (double)(TERMS)[tii_].ref->f[(FR)][cci_];          \
            TASK_CHECK(fabs(gotv_ - expv_) <=                               \
                      2.0e-5 * (1.0 + fabs(expv_)) + 1.0e-12);               \
        }                                                                    \
    } while (0)

/* Same content, but for the 16-bit output and the library's own conversion
 * (clamp + lrintf of the accumulated internal-scale PCM). */
#define CCE_MIX16_CHECK(FR, OC, GOT16, ORDF, TERMS, NT)                     \
    do {                                                                     \
        int cci_;                                                            \
        for (cci_ = 0; cci_ < 1024; cci_++)                                  \
        {                                                                    \
            double expv_ = (double)cce_fsample((ORDF), (FR), (OC), cci_);    \
            int16_t want_;                                                   \
            int got_, diff_;                                                 \
            int tii_;                                                        \
            for (tii_ = 0; tii_ < (NT); tii_++)                              \
                expv_ += (TERMS)[tii_].gain *                               \
                         (double)(TERMS)[tii_].ref->f[(FR)][cci_];          \
            want_ = cce_ref_pcm16(expv_);                                    \
            got_ = (int)cce_s16sample((GOT16), (FR), (OC), cci_);           \
            diff_ = got_ - (int)want_;                                      \
            if (diff_ < 0) diff_ = -diff_;                                   \
            TASK_CHECK(diff_ <= 1);                                          \
        }                                                                    \
    } while (0)

/* Exact equality of one interleaved output channel between two captures. */
#define CCE_CH_EXACT(FR, OC, CHN, A, B)                                     \
    do {                                                                     \
        int cci_;                                                            \
        for (cci_ = 0; cci_ < 1024; cci_++)                                  \
            TASK_CHECK(cce_fsample((A), (FR), (OC), cci_) ==                 \
                       cce_fsample((B), (FR), (OC), cci_));                  \
    } while (0)

/* ================================================================== */
/* group: gain                                                         */
/* ================================================================== */

/* All four gain_element_scale values with gain 2 and 0.5 via the exact
 * formula; CPE cc_l/cc_r = 11 gives an implicit gain-1 left contribution
 * and one Huffman-coded right gain.  Also checks 16-bit conversion, Decode2
 * and the stereo channel count. */
static int case_gain_scale_table(void)
{
    unsigned char asc[64], masc[64];
    size_t ascn = asc_stereo_441(asc);
    size_t mn = asc_mono_441(masc);
    cce_stream comb, ords, refs;
    cce_dec dc, do_, dr, dc16, do16;
    static const unsigned char sc[8] = {0, 0, 1, 1, 2, 2, 3, 3};
    static const int gd[8] = {+8, -8, +4, -4, +2, -2, +1, -1};
    double gv[8];
    int f;

    cce_gen_reset_errors();
    stream_init(&comb); stream_init(&ords); stream_init(&refs);
    for (f = 0; f < 8; f++)
    {
        cce_ics_cfg c1 = cfg_long(150, 0);
        cce_ics_cfg c2 = cfg_long(146, 0);
        cce_ics_cfg cc = cfg_long(120 + (f % 5) * 7, 0);
        cce_cpe_cfg cp;
        cce_target tgt = {1 /* CPE */, 0 /* tag */, 1 /* cc_l */, 1 /* cc_r */};
        cce_bw *w;
        int d = gd[f];
        gv[f] = cce_gain((double)sc[f], d);

        /* combined AU: ordinary stereo CPE0 then CCE0 -> CPE0 (11) */
        w = stream_au(&comb, f);
        memset(&cp, 0, sizeof(cp));
        cp.tag = 0; cp.ms = 0; cp.c1 = &c1; cp.c2 = &c2;
        bw_cpe(w, &cp);
        bw_cce(w, 0, sc[f], &tgt, 1, &cc, &d);
        bw_end(w);
        stream_au_end(&comb, f, w);

        /* ordinary-only control AU */
        w = stream_au(&ords, f);
        bw_cpe(w, &cp);
        bw_end(w);
        stream_au_end(&ords, f, w);

        /* CCE payload as an independent mono SCE reference */
        w = stream_au(&refs, f);
        bw_sce(w, 0, &cc);
        bw_end(w);
        stream_au_end(&refs, f, w);
    }
    TASK_CHECK(cce_gen_failed() == 0);

    TASK_CHECK(decode_all(&dc, asc, ascn, &comb, 2, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&do_, asc, ascn, &ords, 2, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dr, masc, mn, &refs, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dc16, asc, ascn, &comb, 2, 44100, FAAD_FMT_16BIT) == 0);
    TASK_CHECK(decode_all(&do16, asc, ascn, &ords, 2, 44100, FAAD_FMT_16BIT) == 0);
    TASK_CHECK(check_decode2_equals(asc, ascn, &comb, &dc) == 0);

    for (f = 1; f < 8; f++)
    {
        mix_term left = {&dr, 1.0};       /* first contribution is gain 1 */
        mix_term right = {&dr, gv[f]};    /* Huffman-coded gain */
        CCE_MIX_CHECK(f, 0 /* L */, &dc, &do_, &left, 1);
        CCE_MIX_CHECK(f, 1 /* R */, &dc, &do_, &right, 1);
        CCE_MIX16_CHECK(f, 0, &dc16, &do_, &left, 1);
        CCE_MIX16_CHECK(f, 1, &dc16, &do_, &right, 1);
    }

    /* the coupling must be audible in the 16-bit path too */
    {
        unsigned long diff_samples = 0;
        int i;
        for (f = 1; f < 8; f++)
            for (i = 0; i < 1024; i++)
                if (cce_s16sample(&dc16, f, 1 /* R */, i) !=
                    cce_s16sample(&do16, f, 1 /* R */, i))
                    diff_samples++;
        TASK_CHECK(diff_samples > 100);
    }

    cce_dec_close(&dc); cce_dec_close(&do_); cce_dec_close(&dr);
    cce_dec_close(&dc16); cce_dec_close(&do16);
    return 0;
}

/* All four CPE cc_l/cc_r modes (10/01/00/11) with non-unit gain tables and
 * an extra SCE0 target so the CPE contribution is never the implicit first
 * entry.  The layout is PCE SCE0 + CPE0 (3 channels), which also proves
 * that CPE tag 0 and SCE tag 0 are different identities.  The ordinary CPE
 * uses MS stereo. */
static int case_gain_cpe_modes(void)
{
    unsigned char asc[64], masc[64];
    size_t ascn = asc_pce_sce0_cpe0_441(asc);
    size_t mn = asc_mono_441(masc);
    cce_stream comb, ords, refs;
    cce_dec dc, do_, dr, dc16;
    unsigned mode_arr[16], scale_arr[16];
    double gA_arr[16], gB_arr[16];
    int f;

    cce_gen_reset_errors();
    stream_init(&comb); stream_init(&ords); stream_init(&refs);
    for (f = 0; f < 8; f++)
    {
        /* mode cycles 10,01,00,11; scale cycles 0..3 */
        unsigned mode = (unsigned)(f & 3);
        unsigned s = (unsigned)(f & 3);
        static const int D[4] = {8, 4, 2, 1};
        int dA = (f & 1) ? +D[s] : -D[s]; /* gA in {0.5, 2} */
        int dB = 0;                         /* second 11 contribution: g=1 */
        cce_ics_cfg scfg = cfg_long(160 + (f % 4) * 6, 0);
        cce_ics_cfg c1 = cfg_long(152, 0);
        cce_ics_cfg c2 = cfg_long(148, 0);
        cce_ics_cfg cc = cfg_long(126 + (f % 6) * 5, 0);
        cce_cpe_cfg cp;
        cce_target tSce = {0 /* SCE */, 0, 0, 0};
        /* mode index: 0 -> cc_l/cc_r = 10, 1 -> 01, 2 -> 00, 3 -> 11 */
        cce_target tCpe = {1 /* CPE */, 0,
                           (unsigned char)(mode == 0 || mode == 3),
                           (unsigned char)(mode == 1 || mode == 3)};
        cce_target tg[2];
        int gd[2];
        cce_bw *w;

        tg[0] = tSce; tg[1] = tCpe;
        gd[0] = dA; gd[1] = dB;
        mode_arr[f] = mode; scale_arr[f] = s;
        gA_arr[f] = cce_gain((double)s, dA);
        gB_arr[f] = 1.0;

        w = stream_au(&comb, f);
        bw_sce(w, 0, &scfg);
        memset(&cp, 0, sizeof(cp));
        cp.tag = 0; cp.ms = 1; cp.ms_used = 1; cp.c1 = &c1; cp.c2 = &c2;
        bw_cpe(w, &cp);
        bw_cce(w, 0, s, tg, 2, &cc, gd);
        bw_end(w);
        stream_au_end(&comb, f, w);

        w = stream_au(&ords, f);
        bw_sce(w, 0, &scfg);
        bw_cpe(w, &cp);
        bw_end(w);
        stream_au_end(&ords, f, w);

        w = stream_au(&refs, f);
        bw_sce(w, 0, &cc);
        bw_end(w);
        stream_au_end(&refs, f, w);
    }
    TASK_CHECK(cce_gen_failed() == 0);

    TASK_CHECK(decode_all(&dc, asc, ascn, &comb, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&do_, asc, ascn, &ords, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dr, masc, mn, &refs, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dc16, asc, ascn, &comb, 3, 44100, FAAD_FMT_16BIT) == 0);

    for (f = 1; f < 8; f++)
    {
        unsigned mode = mode_arr[f];
        mix_term t0 = {&dr, 1.0};                 /* SCE0 contribution */
        mix_term tA = {&dr, gA_arr[f]};          /* CPE mode contribution */
        mix_term tB = {&dr, gB_arr[f]};          /* second 11 contribution */

        /* output ch0 = PCE SCE tag0, always gets the implicit SCE gain 1 */
        CCE_MIX_CHECK(f, 0, &dc, &do_, &t0, 1);
        CCE_MIX16_CHECK(f, 0, &dc16, &do_, &t0, 1);

        if (mode == 0) { /* 10: left only, gain gA */
            CCE_MIX_CHECK(f, 1, &dc, &do_, &tA, 1);
            CCE_MIX16_CHECK(f, 1, &dc16, &do_, &tA, 1);
            CCE_CH_EXACT(f, 2, 3, &dc, &do_);
        } else if (mode == 1) { /* 01: right only */
            CCE_MIX_CHECK(f, 2, &dc, &do_, &tA, 1);
            CCE_MIX16_CHECK(f, 2, &dc16, &do_, &tA, 1);
            CCE_CH_EXACT(f, 1, 3, &dc, &do_);
        } else if (mode == 2) { /* 00: shared gain on both */
            CCE_MIX_CHECK(f, 1, &dc, &do_, &tA, 1);
            CCE_MIX_CHECK(f, 2, &dc, &do_, &tA, 1);
            CCE_MIX16_CHECK(f, 1, &dc16, &do_, &tA, 1);
            CCE_MIX16_CHECK(f, 2, &dc16, &do_, &tA, 1);
        } else { /* 11: left gA, right gB(=1) */
            CCE_MIX_CHECK(f, 1, &dc, &do_, &tA, 1);
            CCE_MIX_CHECK(f, 2, &dc, &do_, &tB, 1);
            CCE_MIX16_CHECK(f, 1, &dc16, &do_, &tA, 1);
            CCE_MIX16_CHECK(f, 2, &dc16, &do_, &tB, 1);
        }
    }

    cce_dec_close(&dc); cce_dec_close(&do_); cce_dec_close(&dr);
    cce_dec_close(&dc16);
    return 0;
}

/* Two CCE tags in one AU both stacking onto the same SCE0; CCE1 additionally
 * drives the CPE0 left channel through a coded gain.  Unrelated CPE right
 * stays byte-identical to the control decode. */
static int case_gain_two_sources(void)
{
    unsigned char asc[64], masc[64];
    size_t ascn = asc_pce_sce0_cpe0_441(asc);
    size_t mn = asc_mono_441(masc);
    cce_stream comb, ords, ref0s, ref1s;
    cce_dec dc, do_, dr0, dr1;
    double g1[8];
    int f;

    cce_gen_reset_errors();
    stream_init(&comb); stream_init(&ords);
    stream_init(&ref0s); stream_init(&ref1s);
    for (f = 0; f < 8; f++)
    {
        unsigned s = (unsigned)(f & 3);
        static const int D[4] = {8, 4, 2, 1};
        int d = (f & 1) ? +D[s] : -D[s];
        cce_ics_cfg scfg = cfg_long(165, 0);
        cce_ics_cfg c1 = cfg_long(150, 0);
        cce_ics_cfg c2 = cfg_long(142, 0);
        cce_ics_cfg cc0 = cfg_long(124 + (f % 4) * 6, 0);
        cce_ics_cfg cc1 = cfg_long(130 + (f % 5) * 4, 0);
        cce_cpe_cfg cp;
        cce_target tSce = {0, 0, 0, 0};
        cce_target tCpeL = {1, 0, 1, 0}; /* 10 */
        cce_target tg1[2] = {tSce, tCpeL};
        cce_bw *w;
        g1[f] = cce_gain((double)s, d);

        w = stream_au(&comb, f);
        bw_sce(w, 0, &scfg);
        memset(&cp, 0, sizeof(cp));
        cp.tag = 0; cp.ms = 0; cp.c1 = &c1; cp.c2 = &c2;
        bw_cpe(w, &cp);
        bw_cce(w, 0 /* tag 0 */, 0, &tSce, 1, &cc0, NULL);
        bw_cce(w, 1 /* tag 1 */, s, tg1, 2, &cc1, &d);
        bw_end(w);
        stream_au_end(&comb, f, w);

        w = stream_au(&ords, f);
        bw_sce(w, 0, &scfg);
        bw_cpe(w, &cp);
        bw_end(w);
        stream_au_end(&ords, f, w);

        w = stream_au(&ref0s, f);
        bw_sce(w, 0, &cc0);
        bw_end(w);
        stream_au_end(&ref0s, f, w);

        w = stream_au(&ref1s, f);
        bw_sce(w, 0, &cc1);
        bw_end(w);
        stream_au_end(&ref1s, f, w);
    }
    TASK_CHECK(cce_gen_failed() == 0);

    TASK_CHECK(decode_all(&dc, asc, ascn, &comb, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&do_, asc, ascn, &ords, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dr0, masc, mn, &ref0s, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dr1, masc, mn, &ref1s, 1, 44100, FAAD_FMT_FLOAT) == 0);

    for (f = 1; f < 8; f++)
    {
        mix_term src0 = {&dr0, 1.0};
        mix_term src1 = {&dr1, 1.0};      /* CCE1's SCE0 contribution */
        mix_term src1g = {&dr1, g1[f]};   /* CCE1's CPE-L contribution */
        mix_term both[2] = {src0, src1};

        /* SCE0 output (ch0) gets both coupling sources, each gain 1 */
        CCE_MIX_CHECK(f, 0, &dc, &do_, both, 2);
        /* CPE left (ch1) gets CCE1's coded-gain contribution */
        CCE_MIX_CHECK(f, 1, &dc, &do_, &src1g, 1);
        /* CPE right (ch2) is not a target at all: exact equality */
        CCE_CH_EXACT(f, 2, 3, &dc, &do_);
    }

    cce_dec_close(&dc); cce_dec_close(&do_);
    cce_dec_close(&dr0); cce_dec_close(&dr1);
    return 0;
}

/* ================================================================== */
/* group: order                                                        */
/* ================================================================== */

/* CCE placed before the target in even AUs and after it in odd AUs; the
 * deferred end-of-AU resolution must give identical results. */
static int case_order_before_after(void)
{
    unsigned char asc[64];
    size_t ascn = asc_mono_441(asc);
    cce_stream comb, ords, refs;
    cce_dec dc, do_, dr;
    int f;

    cce_gen_reset_errors();
    stream_init(&comb); stream_init(&ords); stream_init(&refs);
    for (f = 0; f < 6; f++)
    {
        cce_ics_cfg sc = cfg_long(176 + (f % 3) * 4, 0);
        cce_ics_cfg cc = cfg_long(120 + f * 5, 0);
        cce_target t = {0, 0, 0, 0};
        cce_bw *w;

        w = stream_au(&comb, f);
        if (f % 2 == 0)
        {
            bw_cce(w, 0, 0, &t, 1, &cc, NULL); /* CCE before SCE */
            bw_sce(w, 0, &sc);
        }
        else
        {
            bw_sce(w, 0, &sc);
            bw_cce(w, 0, 0, &t, 1, &cc, NULL); /* CCE after SCE */
        }
        bw_end(w);
        stream_au_end(&comb, f, w);

        w = stream_au(&ords, f);
        bw_sce(w, 0, &sc);
        bw_end(w);
        stream_au_end(&ords, f, w);

        w = stream_au(&refs, f);
        bw_sce(w, 0, &cc);
        bw_end(w);
        stream_au_end(&refs, f, w);
    }
    TASK_CHECK(cce_gen_failed() == 0);

    TASK_CHECK(decode_all(&dc, asc, ascn, &comb, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&do_, asc, ascn, &ords, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dr, asc, ascn, &refs, 1, 44100, FAAD_FMT_FLOAT) == 0);

    for (f = 1; f < 6; f++)
    {
        mix_term t = {&dr, 1.0};
        CCE_MIX_CHECK(f, 0, &dc, &do_, &t, 1);
    }

    cce_dec_close(&dc); cce_dec_close(&do_); cce_dec_close(&dr);
    return 0;
}

/* One persistent CCE tag switches target across adjacent AUs among SCE0,
 * CPE0-left and CPE0-right; the per-AU target table is re-read. */
static int case_order_target_switch(void)
{
    unsigned char asc[64], masc[64];
    size_t ascn = asc_pce_sce0_cpe0_441(asc);
    size_t mn = asc_mono_441(masc);
    cce_stream comb, ords, refs;
    cce_dec dc, do_, dr;
    int f;

    cce_gen_reset_errors();
    stream_init(&comb); stream_init(&ords); stream_init(&refs);
    for (f = 0; f < 9; f++)
    {
        unsigned kind = (unsigned)(f % 3);
        cce_ics_cfg sc = cfg_long(168 + (f % 4) * 5, 0);
        cce_ics_cfg c1 = cfg_long(150, 0);
        cce_ics_cfg c2 = cfg_long(144, 0);
        cce_ics_cfg cc = cfg_long(122 + (f % 5) * 6, 0);
        cce_cpe_cfg cp;
        cce_target t;
        cce_bw *w;

        memset(&t, 0, sizeof(t));
        if (kind == 0) { t.is_cpe = 0; t.tag = 0; }
        else if (kind == 1) { t.is_cpe = 1; t.tag = 0; t.cc_l = 1; t.cc_r = 0; }
        else { t.is_cpe = 1; t.tag = 0; t.cc_l = 0; t.cc_r = 1; }

        w = stream_au(&comb, f);
        bw_sce(w, 0, &sc);
        memset(&cp, 0, sizeof(cp));
        cp.tag = 0; cp.c1 = &c1; cp.c2 = &c2;
        bw_cpe(w, &cp);
        bw_cce(w, 0, 0, &t, 1, &cc, NULL);
        bw_end(w);
        stream_au_end(&comb, f, w);

        w = stream_au(&ords, f);
        bw_sce(w, 0, &sc);
        bw_cpe(w, &cp);
        bw_end(w);
        stream_au_end(&ords, f, w);

        w = stream_au(&refs, f);
        bw_sce(w, 0, &cc);
        bw_end(w);
        stream_au_end(&refs, f, w);
    }
    TASK_CHECK(cce_gen_failed() == 0);

    TASK_CHECK(decode_all(&dc, asc, ascn, &comb, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&do_, asc, ascn, &ords, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dr, masc, mn, &refs, 1, 44100, FAAD_FMT_FLOAT) == 0);

    for (f = 1; f < 9; f++)
    {
        unsigned kind = (unsigned)(f % 3);
        mix_term t = {&dr, 1.0};
        if (kind == 0)
        {
            CCE_MIX_CHECK(f, 0, &dc, &do_, &t, 1);
            CCE_CH_EXACT(f, 1, 3, &dc, &do_);
            CCE_CH_EXACT(f, 2, 3, &dc, &do_);
        }
        else if (kind == 1)
        {
            CCE_MIX_CHECK(f, 1, &dc, &do_, &t, 1);
            CCE_CH_EXACT(f, 0, 3, &dc, &do_);
            CCE_CH_EXACT(f, 2, 3, &dc, &do_);
        }
        else
        {
            CCE_MIX_CHECK(f, 2, &dc, &do_, &t, 1);
            CCE_CH_EXACT(f, 0, 3, &dc, &do_);
            CCE_CH_EXACT(f, 1, 3, &dc, &do_);
        }
    }

    cce_dec_close(&dc); cce_dec_close(&do_); cce_dec_close(&dr);
    return 0;
}

/* Targets are resolved by (element type, tag), never by encounter order:
 * PCE declares SCE tag2 and CPE tag5, the CPE is sent before the SCE and
 * the CCE alternates between the two non-zero-tag identities. */
static int case_order_tag_identity(void)
{
    unsigned char asc[64], masc[64];
    size_t ascn = asc_pce_tags_2_5_441(asc);
    size_t mn = asc_mono_441(masc);
    cce_stream comb, ords, refs;
    cce_dec dc, do_, dr;
    int f;

    cce_gen_reset_errors();
    stream_init(&comb); stream_init(&ords); stream_init(&refs);
    for (f = 0; f < 4; f++)
    {
        cce_ics_cfg s2 = cfg_long(160 + f * 6, 0);
        cce_ics_cfg c5l = cfg_long(150, 0);
        cce_ics_cfg c5r = cfg_long(146, 0);
        cce_ics_cfg cc = cfg_long(128 + f * 4, 0);
        cce_cpe_cfg cp;
        cce_target t;
        int gd0 = 0;
        cce_bw *w;

        memset(&t, 0, sizeof(t));
        if (f % 2 == 0) { t.is_cpe = 0; t.tag = 2; }        /* SCE tag 2 */
        else { t.is_cpe = 1; t.tag = 5; t.cc_l = 1; t.cc_r = 1; } /* CPE tag 5 */

        w = stream_au(&comb, f);
        /* CPE tag5 first, SCE tag2 second (reverse of PCE declaration) */
        memset(&cp, 0, sizeof(cp));
        cp.tag = 5; cp.c1 = &c5l; cp.c2 = &c5r;
        bw_cpe(w, &cp);
        bw_sce(w, 2, &s2);
        if (f % 2 == 0)
            bw_cce(w, 0, 0, &t, 1, &cc, NULL);
        else
            bw_cce(w, 0, 0, &t, 1, &cc, &gd0); /* 11: one coded right gain */
        bw_end(w);
        stream_au_end(&comb, f, w);

        w = stream_au(&ords, f);
        bw_cpe(w, &cp);
        bw_sce(w, 2, &s2);
        bw_end(w);
        stream_au_end(&ords, f, w);

        w = stream_au(&refs, f);
        bw_sce(w, 0, &cc);
        bw_end(w);
        stream_au_end(&refs, f, w);
    }
    TASK_CHECK(cce_gen_failed() == 0);

    TASK_CHECK(decode_all(&dc, asc, ascn, &comb, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&do_, asc, ascn, &ords, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dr, masc, mn, &refs, 1, 44100, FAAD_FMT_FLOAT) == 0);

    for (f = 1; f < 4; f++)
    {
        mix_term t = {&dr, 1.0};
        if (f % 2 == 0)
        {
            /* SCE tag2 is PCE output channel 0 */
            CCE_MIX_CHECK(f, 0, &dc, &do_, &t, 1);
        }
        else
        {
            /* CPE tag5 routes to output channels 1 (left) and 2 (right);
             * mode 11 with d=0 gives both gains 1 */
            CCE_MIX_CHECK(f, 1, &dc, &do_, &t, 1);
            CCE_MIX_CHECK(f, 2, &dc, &do_, &t, 1);
        }
    }

    cce_dec_close(&dc); cce_dec_close(&do_); cce_dec_close(&dr);
    return 0;
}

/* All required hard errors: undeclared target, duplicate audio identity,
 * duplicate CCE tag, more than two CCEs and unsupported CCE forms.  Error
 * frames return the specific code and no PCM; the decoder recovers after. */
static int expect_single_error(const unsigned char *asc, size_t ascn,
                               cce_stream *s, unsigned want)
{
    cce_dec d;
    int rc;
    if (cce_dec_open(&d, asc, ascn, FAAD_FMT_FLOAT) != 0)
        return 1;
    rc = cce_dec_feed(&d, s->au[0].b, s->au[0].n);
    TASK_CHECK(rc == (int)want);
    TASK_CHECK(d.info[0].error == want);
    TASK_CHECK(d.f[0] == NULL); /* no captured PCM for the error frame */
    cce_dec_close(&d);
    return 0;
}

static int case_order_validation_errors(void)
{
    unsigned char masc[64];
    size_t mn = asc_mono_441(masc);
    cce_stream s;
    cce_ics_cfg sc = cfg_long(170, 0);
    cce_ics_cfg cc = cfg_long(130, 0);
    cce_target tSce0 = {0, 0, 0, 0};
    cce_target tSce9 = {0, 9, 0, 0};
    cce_target tCpe0_11 = {1, 0, 1, 1};
    int d0 = 0;
    cce_bw *w;

    cce_gen_reset_errors();

    /* undeclared SCE target tag 9 */
    stream_init(&s);
    w = stream_au(&s, 0);
    bw_sce(w, 0, &sc);
    bw_cce(w, 0, 0, &tSce9, 1, &cc, NULL);
    bw_end(w);
    stream_au_end(&s, 0, w);
    TASK_CHECK(expect_single_error(masc, mn, &s, CCE_ERR_TARGET) == 0);

    /* undeclared CPE target on a mono layout */
    stream_init(&s);
    w = stream_au(&s, 0);
    bw_sce(w, 0, &sc);
    bw_cce(w, 0, 0, &tCpe0_11, 1, &cc, &d0);
    bw_end(w);
    stream_au_end(&s, 0, w);
    TASK_CHECK(expect_single_error(masc, mn, &s, CCE_ERR_TARGET) == 0);

    /* duplicate ordinary audio identity: two SCE tag 0 in one AU */
    {
        cce_ics_cfg sc2 = cfg_long(172, 0);
        stream_init(&s);
        w = stream_au(&s, 0);
        bw_sce(w, 0, &sc);
        bw_sce(w, 0, &sc2);
        bw_end(w);
        stream_au_end(&s, 0, w);
    }
    TASK_CHECK(expect_single_error(masc, mn, &s, CCE_ERR_DUP_AUDIO) == 0);

    /* duplicate CCE tag within the AU */
    stream_init(&s);
    w = stream_au(&s, 0);
    bw_sce(w, 0, &sc);
    bw_cce(w, 0, 0, &tSce0, 1, &cc, NULL);
    bw_cce_header_raw(w, 0, 1, 1, 0, 0, &tSce0, 1);
    bw_end(w);
    stream_au_end(&s, 0, w);
    TASK_CHECK(expect_single_error(masc, mn, &s, CCE_ERR_DUP_CCE_TAG) == 0);

    /* three CCEs in one AU */
    stream_init(&s);
    w = stream_au(&s, 0);
    bw_sce(w, 0, &sc);
    bw_cce(w, 0, 0, &tSce0, 1, &cc, NULL);
    bw_cce(w, 1, 0, &tSce0, 1, &cc, NULL);
    bw_cce(w, 2, 0, &tSce0, 1, &cc, NULL);
    bw_end(w);
    stream_au_end(&s, 0, w);
    TASK_CHECK(expect_single_error(masc, mn, &s, CCE_ERR_TOO_MANY_CCE) == 0);

    /* unsupported ind_sw_cce_flag == 0 */
    stream_init(&s);
    w = stream_au(&s, 0);
    bw_sce(w, 0, &sc);
    bw_cce_header_raw(w, 0, 0, 1, 0, 0, &tSce0, 1);
    bw_end(w);
    stream_au_end(&s, 0, w);
    TASK_CHECK(expect_single_error(masc, mn, &s, CCE_ERR_UNSUPPORTED) == 0);

    /* unsupported cc_domain == 0 */
    stream_init(&s);
    w = stream_au(&s, 0);
    bw_sce(w, 0, &sc);
    bw_cce_header_raw(w, 0, 1, 0, 0, 0, &tSce0, 1);
    bw_end(w);
    stream_au_end(&s, 0, w);
    TASK_CHECK(expect_single_error(masc, mn, &s, CCE_ERR_UNSUPPORTED) == 0);

    /* unsupported gain_element_sign == 1 */
    stream_init(&s);
    w = stream_au(&s, 0);
    bw_sce(w, 0, &sc);
    bw_cce_header_raw(w, 0, 1, 1, 1, 0, &tSce0, 1);
    bw_end(w);
    stream_au_end(&s, 0, w);
    TASK_CHECK(expect_single_error(masc, mn, &s, CCE_ERR_UNSUPPORTED) == 0);

    /* after an error the same handle decodes a good frame and outputs PCM */
    {
        cce_dec d;
        cce_stream good;
        cce_bw *gw;
        cce_target t = {0, 0, 0, 0};
        if (cce_dec_open(&d, masc, mn, FAAD_FMT_FLOAT) != 0)
            return 1;
        stream_init(&s);
        w = stream_au(&s, 0);
        bw_sce(w, 0, &sc);
        bw_cce(w, 0, 0, &tSce9, 1, &cc, NULL);
        bw_end(w);
        stream_au_end(&s, 0, w);
        TASK_CHECK(cce_dec_feed(&d, s.au[0].b, s.au[0].n) == CCE_ERR_TARGET);

        stream_init(&good);
        gw = stream_au(&good, 0);
        bw_sce(gw, 0, &sc);
        bw_cce(gw, 0, 0, &t, 1, &cc, NULL);
        bw_end(gw);
        stream_au_end(&good, 0, gw);
        TASK_CHECK(cce_dec_feed(&d, good.au[0].b, good.au[0].n) == 0);
        TASK_CHECK(d.info[1].error == 0);
        TASK_CHECK(d.f[1] != NULL);
        cce_dec_close(&d);
    }

    TASK_CHECK(cce_gen_failed() == 0);
    return 0;
}

/* ================================================================== */
/* group: history                                                      */
/* ================================================================== */

/* Continuous tail through long -> LONG_START -> eight short -> LONG_STOP
 * -> long for BOTH the ordinary channel and the CCE tag, with TNS on two
 * long CCE frames.  The per-tag overlap and previous window shape must
 * carry the CCE through every transition; the independent SCE reference
 * follows the identical window sequence. */
static int case_history_window_transitions(void)
{
    unsigned char asc[64];
    size_t ascn = asc_mono_441(asc);
    cce_stream comb, ords, refs;
    cce_dec dc, do_, dr;
    int f;
    const int N = 12;

    cce_gen_reset_errors();
    stream_init(&comb); stream_init(&ords); stream_init(&refs);
    for (f = 0; f < N; f++)
    {
        cce_ics_cfg sc = cfg_window_seq(f, 172 + (f % 4) * 5);
        cce_ics_cfg cc = cfg_window_seq(f, 126 + (f % 6) * 6);
        cce_target t = {0, 0, 0, 0};
        cce_bw *w;

        w = stream_au(&comb, f);
        bw_sce(w, 0, &sc);
        bw_cce(w, 0, 0, &t, 1, &cc, NULL);
        bw_end(w);
        stream_au_end(&comb, f, w);

        w = stream_au(&ords, f);
        bw_sce(w, 0, &sc);
        bw_end(w);
        stream_au_end(&ords, f, w);

        w = stream_au(&refs, f);
        bw_sce(w, 0, &cc);
        bw_end(w);
        stream_au_end(&refs, f, w);
    }
    TASK_CHECK(cce_gen_failed() == 0);

    TASK_CHECK(decode_all(&dc, asc, ascn, &comb, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&do_, asc, ascn, &ords, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dr, asc, ascn, &refs, 1, 44100, FAAD_FMT_FLOAT) == 0);

    for (f = 1; f < N; f++)
    {
        mix_term t = {&dr, 1.0};
        CCE_MIX_CHECK(f, 0, &dc, &do_, &t, 1);
    }

    cce_dec_close(&dc); cce_dec_close(&do_); cce_dec_close(&dr);
    return 0;
}

/* Seek and reinitialisation must clear CCE tag history.  Differential
 * oracle: two handles share identical pre-seek history; after seek only the
 * CCE state of one is reset, so their frame-P output difference equals the
 * difference between a zero-history CCE decode (fresh SCE reference of the
 * same AU) and the continuous CCE reference at that AU.  The same check is
 * repeated after NeAACDecInit2 on a third handle. */
static int check_seek_delta(const cce_dec *resetd, const cce_dec *contd,
                            const cce_dec *fresh, const cce_dec *longref,
                            int fr)
{
    double maxd = 0.0;
    int i;
    for (i = 0; i < 1024; i++)
    {
        double ed = (double)fresh->f[0][i] - (double)longref->f[fr][i];
        double gd = (double)resetd->f[fr][i] - (double)contd->f[fr][i];
        TASK_CHECK(fabs(gd - ed) <= 2.0e-5 * (1.0 + fabs(ed)) + 1.0e-12);
        if (fabs(ed) > maxd)
            maxd = fabs(ed);
    }
    TASK_CHECK(maxd > 1.0e-6); /* history really matters for this material */
    return 0;
}

static int case_history_seek_rebuild(void)
{
    unsigned char asc[64];
    size_t ascn = asc_mono_441(asc);
    cce_stream comb, refs;
    cce_dec da, db, dr, df, de;
    int f;
    const int N = 8;
    const int PRE = 6;
    const int P = 6;

    cce_gen_reset_errors();
    stream_init(&comb); stream_init(&refs);
    for (f = 0; f < N; f++)
    {
        cce_ics_cfg sc = cfg_long(174 + (f % 3) * 4, 0);
        cce_ics_cfg cc = cfg_long(128 + (f % 5) * 7, 0);
        cce_target t = {0, 0, 0, 0};
        cce_bw *w;

        w = stream_au(&comb, f);
        bw_sce(w, 0, &sc);
        bw_cce(w, 0, 0, &t, 1, &cc, NULL);
        bw_end(w);
        stream_au_end(&comb, f, w);

        w = stream_au(&refs, f);
        bw_sce(w, 0, &cc);
        bw_end(w);
        stream_au_end(&refs, f, w);
    }
    TASK_CHECK(cce_gen_failed() == 0);

    if (cce_dec_open(&da, asc, ascn, FAAD_FMT_FLOAT) != 0) return 1;
    if (cce_dec_open(&db, asc, ascn, FAAD_FMT_FLOAT) != 0) return 1;
    if (cce_dec_open(&dr, asc, ascn, FAAD_FMT_FLOAT) != 0) return 1;
    if (cce_dec_open(&df, asc, ascn, FAAD_FMT_FLOAT) != 0) return 1;
    if (cce_dec_open(&de, asc, ascn, FAAD_FMT_FLOAT) != 0) return 1;

    for (f = 0; f < PRE; f++)
    {
        TASK_CHECK(cce_dec_feed(&da, comb.au[f].b, comb.au[f].n) == 0);
        TASK_CHECK(cce_dec_feed(&db, comb.au[f].b, comb.au[f].n) == 0);
        TASK_CHECK(cce_dec_feed(&dr, refs.au[f].b, refs.au[f].n) == 0);
    }
    for (f = PRE; f < N; f++)
        TASK_CHECK(cce_dec_feed(&dr, refs.au[f].b, refs.au[f].n) == 0);

    /* fresh zero-history CCE reference: decode AU P as its first frame */
    TASK_CHECK(cce_dec_feed(&df, refs.au[P].b, refs.au[P].n) == 0);

    /* seek on da: CCE history must be dropped */
    NeAACDecPostSeekReset(da.h, -1);
    TASK_CHECK(cce_dec_feed(&da, comb.au[P].b, comb.au[P].n) == 0);
    TASK_CHECK(cce_dec_feed(&db, comb.au[P].b, comb.au[P].n) == 0);
    TASK_CHECK(da.info[P].error == 0 && db.info[P].error == 0);
    TASK_CHECK(check_seek_delta(&da, &db, &df, &dr, P) == 0);

    /* reinitialisation on de after the same pre-history */
    for (f = 0; f < PRE; f++)
        TASK_CHECK(cce_dec_feed(&de, comb.au[f].b, comb.au[f].n) == 0);
    TASK_CHECK(cce_dec_reinit(&de, asc, ascn) == 0);
    TASK_CHECK(cce_dec_feed(&de, comb.au[P].b, comb.au[P].n) == 0);
    TASK_CHECK(de.info[P].error == 0);
    TASK_CHECK(check_seek_delta(&de, &db, &df, &dr, P) == 0);

    cce_dec_close(&da); cce_dec_close(&db); cce_dec_close(&dr);
    cce_dec_close(&df); cce_dec_close(&de);
    return 0;
}

/* Two decoder instances with different layouts, CCE tags and window
 * patterns are driven in alternating AU order; each keeps its own tag
 * history and matches its own reference. */
static int case_history_two_instances(void)
{
    unsigned char ascA[64], ascB[64], masc[64];
    size_t an = asc_mono_441(ascA);
    size_t bn = asc_pce_sce0_cpe0_441(ascB);
    size_t mn = asc_mono_441(masc);
    cce_stream cA, oA, rA;
    cce_stream cB, oB, rB;
    cce_dec dA, dOa, dRa, dB, dOb, dRb;
    int f;
    const int N = 8;

    cce_gen_reset_errors();
    stream_init(&cA); stream_init(&oA); stream_init(&rA);
    stream_init(&cB); stream_init(&oB); stream_init(&rB);

    for (f = 0; f < N; f++)
    {
        /* instance A: mono 44.1, CCE tag 0, all long with TNS on f==3 */
        cce_ics_cfg sa = cfg_long(170 + f * 4, 0);
        cce_ics_cfg ca = cfg_long(126 + f * 6, (f == 3) ? 1 : 0);
        cce_target tA = {0, 0, 0, 0};
        cce_bw *w;

        w = stream_au(&cA, f);
        bw_sce(w, 0, &sa);
        bw_cce(w, 0 /* tag 0 */, 0, &tA, 1, &ca, NULL);
        bw_end(w); stream_au_end(&cA, f, w);

        w = stream_au(&oA, f);
        bw_sce(w, 0, &sa); bw_end(w); stream_au_end(&oA, f, w);

        w = stream_au(&rA, f);
        bw_sce(w, 0, &ca); bw_end(w); stream_au_end(&rA, f, w);

        /* instance B: PCE3 layout, CCE tag 3, short-block window pattern,
         * targeting CPE0 mode 00 (shared gain) */
        {
            cce_ics_cfg sb0 = cfg_long(160 + f * 3, 0);
            cce_ics_cfg cb = cfg_window_seq(f + 4, 130 + f * 5);
            cce_ics_cfg b1 = cfg_long(150, 0);
            cce_ics_cfg b2 = cfg_long(144, 0);
            cce_cpe_cfg cp;
            cce_target tB = {1, 0, 0, 0};
            w = stream_au(&cB, f);
            bw_sce(w, 0, &sb0);
            memset(&cp, 0, sizeof(cp));
            cp.tag = 0; cp.c1 = &b1; cp.c2 = &b2;
            bw_cpe(w, &cp);
            bw_cce(w, 3 /* tag 3 */, 0, &tB, 1, &cb, NULL);
            bw_end(w); stream_au_end(&cB, f, w);

            w = stream_au(&oB, f);
            bw_sce(w, 0, &sb0);
            bw_cpe(w, &cp);
            bw_end(w); stream_au_end(&oB, f, w);

            w = stream_au(&rB, f);
            bw_sce(w, 0, &cb); bw_end(w); stream_au_end(&rB, f, w);
        }
    }
    TASK_CHECK(cce_gen_failed() == 0);

    TASK_CHECK(decode_all(&dOa, ascA, an, &oA, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dRa, ascA, an, &rA, 1, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dOb, ascB, bn, &oB, 3, 44100, FAAD_FMT_FLOAT) == 0);
    TASK_CHECK(decode_all(&dRb, masc, mn, &rB, 1, 44100, FAAD_FMT_FLOAT) == 0);

    /* interleaved decode calls on the two combined instances */
    if (cce_dec_open(&dA, ascA, an, FAAD_FMT_FLOAT) != 0) return 1;
    if (cce_dec_open(&dB, ascB, bn, FAAD_FMT_FLOAT) != 0) return 1;
    TASK_CHECK(dA.asc_ch == 1 && dA.rate == 44100);
    TASK_CHECK(dB.asc_ch == 3 && dB.rate == 44100);
    for (f = 0; f < N; f++)
    {
        TASK_CHECK(cce_dec_feed(&dA, cA.au[f].b, cA.au[f].n) == 0);
        TASK_CHECK(cce_dec_feed(&dB, cB.au[f].b, cB.au[f].n) == 0);
        TASK_CHECK(dA.info[f].bytesconsumed == cA.au[f].n);
        TASK_CHECK(dB.info[f].bytesconsumed == cB.au[f].n);
    }

    for (f = 1; f < N; f++)
    {
        mix_term ta = {&dRa, 1.0};
        mix_term tb = {&dRb, 1.0};
        CCE_MIX_CHECK(f, 0, &dA, &dOa, &ta, 1);
        /* instance B ch0 is SCE0; the CCE targets CPE0 shared -> ch1/ch2 */
        CCE_MIX_CHECK(f, 1, &dB, &dOb, &tb, 1);
        CCE_MIX_CHECK(f, 2, &dB, &dOb, &tb, 1);
    }

    cce_dec_close(&dA); cce_dec_close(&dOa); cce_dec_close(&dRa);
    cce_dec_close(&dB); cce_dec_close(&dOb); cce_dec_close(&dRb);
    return 0;
}

/* Layout/API conventions across 1/2/3/8 channels and both sample rates:
 * no-CCE controls, Decode vs Decode2, the 16-bit entry, channel counts and
 * the first-frame suppression; plus an 8-channel PCE with a CCE routing
 * into the third CPE's left output. */
static int case_history_api_conventions(void)
{
    unsigned char asc[64];
    cce_stream ctrl;
    cce_dec dc, d16;
    int f;

    cce_gen_reset_errors();

    /* ---- mono 44.1 control ---- */
    {
        size_t an = asc_mono_441(asc);
        stream_init(&ctrl);
        for (f = 0; f < 4; f++)
        {
            cce_ics_cfg c = cfg_long(170 + f * 8, 0);
            cce_bw *w = stream_au(&ctrl, f);
            bw_sce(w, 0, &c); bw_end(w); stream_au_end(&ctrl, f, w);
        }
        TASK_CHECK(decode_all(&dc, asc, an, &ctrl, 1, 44100, FAAD_FMT_FLOAT) == 0);
        TASK_CHECK(check_decode2_equals(asc, an, &ctrl, &dc) == 0);
        TASK_CHECK(decode_all(&d16, asc, an, &ctrl, 1, 44100, FAAD_FMT_16BIT) == 0);
        cce_dec_close(&dc); cce_dec_close(&d16);
    }

    /* ---- stereo 48 kHz control ---- */
    {
        cce_dec d48;
        size_t an = asc_stereo_48k(asc);
        stream_init(&ctrl);
        for (f = 0; f < 4; f++)
        {
            cce_ics_cfg c1 = cfg_long(150 + f * 6, 0);
            cce_ics_cfg c2 = cfg_long(146 + f * 6, 0);
            cce_cpe_cfg cp;
            cce_bw *w = stream_au(&ctrl, f);
            memset(&cp, 0, sizeof(cp));
            cp.tag = 0; cp.c1 = &c1; cp.c2 = &c2;
            bw_cpe(w, &cp); bw_end(w); stream_au_end(&ctrl, f, w);
        }
        TASK_CHECK(decode_all(&dc, asc, an, &ctrl, 2, 48000, FAAD_FMT_FLOAT) == 0);
        TASK_CHECK(check_decode2_equals(asc, an, &ctrl, &dc) == 0);
        TASK_CHECK(decode_all(&d48, asc, an, &ctrl, 2, 48000, FAAD_FMT_16BIT) == 0);
        cce_dec_close(&dc); cce_dec_close(&d48);
    }

    /* ---- PCE3 44.1 control ---- */
    {
        cce_dec d3;
        size_t an = asc_pce_sce0_cpe0_441(asc);
        stream_init(&ctrl);
        for (f = 0; f < 4; f++)
        {
            cce_ics_cfg s = cfg_long(165 + f * 5, 0);
            cce_ics_cfg c1 = cfg_long(150, 0);
            cce_ics_cfg c2 = cfg_long(144, 0);
            cce_cpe_cfg cp;
            cce_bw *w = stream_au(&ctrl, f);
            bw_sce(w, 0, &s);
            memset(&cp, 0, sizeof(cp));
            cp.tag = 0; cp.c1 = &c1; cp.c2 = &c2;
            bw_cpe(w, &cp); bw_end(w); stream_au_end(&ctrl, f, w);
        }
        TASK_CHECK(decode_all(&dc, asc, an, &ctrl, 3, 44100, FAAD_FMT_FLOAT) == 0);
        TASK_CHECK(check_decode2_equals(asc, an, &ctrl, &dc) == 0);
        TASK_CHECK(decode_all(&d3, asc, an, &ctrl, 3, 44100, FAAD_FMT_16BIT) == 0);
        cce_dec_close(&dc); cce_dec_close(&d3);
    }

    /* ---- PCE8: four CPEs + one CCE targeting CPE tag2 left (oc 4) ---- */
    {
        unsigned char masc[64];
        cce_stream comb8, ord8, ref8;
        cce_dec d8, d8o, dr8, d8_16;
        size_t an = asc_pce_4cpe_441(asc);
        size_t mn = asc_mono_441(masc);
        cce_target t = {1, 2 /* CPE tag 2 */, 1 /* cc_l */, 0 /* cc_r */};
        int k, i;
        stream_init(&comb8); stream_init(&ord8); stream_init(&ref8);
        for (f = 0; f < 4; f++)
        {
            cce_ics_cfg ccs[4];
            cce_ics_cfg cc = cfg_long(128 + f * 6, 0);
            cce_bw *w;
            for (k = 0; k < 4; k++)
                ccs[k] = cfg_long(150 + k * 8 + f * 3, 0);

            w = stream_au(&comb8, f);
            for (k = 0; k < 4; k++)
            {
                cce_cpe_cfg cp;
                memset(&cp, 0, sizeof(cp));
                cp.tag = (unsigned char)k; cp.c1 = &ccs[k]; cp.c2 = &ccs[k];
                bw_cpe(w, &cp);
            }
            bw_cce(w, 0, 0, &t, 1, &cc, NULL);
            bw_end(w); stream_au_end(&comb8, f, w);

            w = stream_au(&ord8, f);
            for (k = 0; k < 4; k++)
            {
                cce_cpe_cfg cp;
                memset(&cp, 0, sizeof(cp));
                cp.tag = (unsigned char)k; cp.c1 = &ccs[k]; cp.c2 = &ccs[k];
                bw_cpe(w, &cp);
            }
            bw_end(w); stream_au_end(&ord8, f, w);

            w = stream_au(&ref8, f);
            bw_sce(w, 0, &cc); bw_end(w); stream_au_end(&ref8, f, w);
        }
        TASK_CHECK(cce_gen_failed() == 0);

        TASK_CHECK(decode_all(&d8, asc, an, &comb8, 8, 44100, FAAD_FMT_FLOAT) == 0);
        TASK_CHECK(decode_all(&d8o, asc, an, &ord8, 8, 44100, FAAD_FMT_FLOAT) == 0);
        TASK_CHECK(decode_all(&dr8, masc, mn, &ref8, 1, 44100, FAAD_FMT_FLOAT) == 0);
        TASK_CHECK(check_decode2_equals(asc, an, &comb8, &d8) == 0);
        TASK_CHECK(decode_all(&d8_16, asc, an, &comb8, 8, 44100, FAAD_FMT_16BIT) == 0);

        for (f = 1; f < 4; f++)
        {
            mix_term term = {&dr8, 1.0};
            /* CPE tag2 base output channel is 4 (four CPEs in PCE order) */
            CCE_MIX_CHECK(f, 4, &d8, &d8o, &term, 1);
            /* its right channel (oc 5) is not targeted */
            for (i = 0; i < 1024; i++)
                TASK_CHECK(d8.f[f][i * 8 + 5] == d8o.f[f][i * 8 + 5]);
        }

        cce_dec_close(&d8); cce_dec_close(&d8o);
        cce_dec_close(&dr8); cce_dec_close(&d8_16);
    }

    TASK_CHECK(cce_gen_failed() == 0);
    return 0;
}

/* ------------------------------------------------------------------ */
/* task registration                                                   */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] =
{
    {"gain",    "gain_scale_table",        case_gain_scale_table},
    {"gain",    "gain_cpe_modes",          case_gain_cpe_modes},
    {"gain",    "gain_two_sources",        case_gain_two_sources},
    {"order",   "order_before_after",      case_order_before_after},
    {"order",   "order_target_switch",     case_order_target_switch},
    {"order",   "order_tag_identity",      case_order_tag_identity},
    {"order",   "order_validation_errors", case_order_validation_errors},
    {"history", "history_window_transitions", case_history_window_transitions},
    {"history", "history_seek_rebuild",    case_history_seek_rebuild},
    {"history", "history_two_instances",   case_history_two_instances},
    {"history", "history_api_conventions", case_history_api_conventions},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
