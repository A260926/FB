/*
 * target_cases.c - task3 verification suite for the fixed 3.0-layout
 * (C SCE tag=0 + L/R CPE tag=0) VisualOn AAC-LC path.
 *
 * Registers three groups per task_support/check.h:
 *   elements - independent bit-reader walk of both elements + spectra/tail,
 *              raw/ADTS element identity, independent center switching;
 *   budget   - independent 64-bit ledger cross-check, rate/cap formulas,
 *              PE-driven cross-element swap transfer with quantization
 *              impact, pressure/no-truncation;
 *   stream   - irregular even-byte chunking, partial tail rules, full
 *              bulk input, two interleaved instances, legacy mono/stereo
 *              golden byte comparison.
 *
 * Every assertion checks REAL encoded data (bitstream bytes and the
 * read-only observation snapshots); configuration arrays never substitute
 * for encoding evidence.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "check.h"
#include "voAAC.h"
#include "cmnMemory.h"
#include "task3_obs.h"
#include "target_pcm.h"
#include "target_reader.h"
#include "target_ledger.h"
#include "golden_data.h"

/* ---------------------------------------------------------------- API --- */

static VO_AUDIO_CODECAPI g_api;
static VO_MEM_OPERATOR g_mem;
static int g_api_ready;

static void t3_api_init(void)
{
    if (g_api_ready) return;
    if (voGetAACEncAPI(&g_api) != VO_ERR_NONE) {
        printf("FATAL voGetAACEncAPI failed\n");
        exit(99);
    }
    g_mem.Alloc = cmnMemAlloc;
    g_mem.Copy = cmnMemCopy;
    g_mem.Free = cmnMemFree;
    g_mem.Set = cmnMemSet;
    g_mem.Check = cmnMemCheck;
    g_api_ready = 1;
    t3r_build_trees();
}

static VO_HANDLE t3_open(int bitRate, int adtsUsed)
{
    VO_HANDLE h = 0;
    VO_CODEC_INIT_USERDATA u;
    AACENC_PARAM p;
    t3_api_init();
    memset(&u, 0, sizeof(u));
    u.memflag = VO_IMF_USERMEMOPERATOR;
    u.memData = &g_mem;
    if (g_api.Init(&h, VO_AUDIO_CodingAAC, &u) != VO_ERR_NONE || h == 0)
        return 0;
    memset(&p, 0, sizeof(p));
    p.sampleRate = 48000;
    p.bitRate = bitRate;
    p.nChannels = 3;
    p.adtsUsed = (short)adtsUsed;
    if (g_api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) != VO_ERR_NONE) {
        g_api.Uninit(h);
        return 0;
    }
    return h;
}

static void t3_close(VO_HANDLE h)
{
    if (h) g_api.Uninit(h);
}

/* Open the legacy 1/2-channel path (used by the golden byte comparison). */
static VO_HANDLE t3_open_ch(int channels, int bitRate, int adtsUsed)
{
    VO_HANDLE h = 0;
    VO_CODEC_INIT_USERDATA u;
    AACENC_PARAM p;
    t3_api_init();
    memset(&u, 0, sizeof(u));
    u.memflag = VO_IMF_USERMEMOPERATOR;
    u.memData = &g_mem;
    if (g_api.Init(&h, VO_AUDIO_CodingAAC, &u) != VO_ERR_NONE || h == 0)
        return 0;
    memset(&p, 0, sizeof(p));
    p.sampleRate = 48000;
    p.bitRate = bitRate;
    p.nChannels = (short)channels;
    p.adtsUsed = (short)adtsUsed;
    if (g_api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) != VO_ERR_NONE) {
        g_api.Uninit(h);
        return 0;
    }
    return h;
}

typedef struct {
    unsigned char b[65536];
    unsigned len;
    unsigned rc;
    Task3FrameStats st;
} T3Frame;

/* Encode exactly one interleaved 1024-sample-per-channel (3072 shorts) frame
 * through the public SetInputData/GetOutputData API. */
static int t3_encode_one(VO_HANDLE h, const int16_t *pcm3, T3Frame *fr)
{
    VO_CODECBUFFER in, ob;
    VO_AUDIO_OUTPUTINFO info;
    memset(&in, 0, sizeof(in));
    memset(&ob, 0, sizeof(ob));
    memset(&info, 0, sizeof(info));
    in.Buffer = (VO_PBYTE)pcm3;
    in.Length = (unsigned long)(T3_FRAME_SAMPLES * T3_CHANNELS * sizeof(int16_t));
    ob.Buffer = fr->b;
    ob.Length = sizeof(fr->b);
    fr->len = 0;
    fr->rc = 0xffffffffu;
    if (g_api.SetInputData(h, &in) != VO_ERR_NONE)
        return -1;
    fr->rc = g_api.GetOutputData(h, &ob, &info);
    fr->len = ob.Length;
    Task3GetLastStats(h, &fr->st);
    return (int)fr->rc;
}

/* Channel-count-aware variant for the legacy mono/stereo golden case. */
static int t3_encode_one_ch(VO_HANDLE h, const int16_t *pcm, int channels,
                            T3Frame *fr)
{
    VO_CODECBUFFER in, ob;
    VO_AUDIO_OUTPUTINFO info;
    memset(&in, 0, sizeof(in));
    memset(&ob, 0, sizeof(ob));
    memset(&info, 0, sizeof(info));
    in.Buffer = (VO_PBYTE)pcm;
    in.Length = (unsigned long)(T3_FRAME_SAMPLES * channels * sizeof(int16_t));
    ob.Buffer = fr->b;
    ob.Length = sizeof(fr->b);
    fr->len = 0;
    fr->rc = 0xffffffffu;
    if (g_api.SetInputData(h, &in) != VO_ERR_NONE)
        return -1;
    fr->rc = g_api.GetOutputData(h, &ob, &info);
    fr->len = ob.Length;
    Task3GetLastStats(h, &fr->st);
    return (int)fr->rc;
}

/* ---- accumulating sink for chunked / bulk drains ---- */
typedef struct {
    unsigned char *bytes;
    size_t len, cap;
    unsigned *flen;
    size_t nf, fcap;
    Task3FrameStats *st;
} T3Sink;

static void t3_sink_init(T3Sink *s) { memset(s, 0, sizeof(*s)); }
static void t3_sink_free(T3Sink *s)
{
    free(s->bytes); free(s->flen); free(s->st);
    memset(s, 0, sizeof(*s));
}

static void t3_sink_add(T3Sink *s, const unsigned char *d, unsigned n,
                        const Task3FrameStats *st)
{
    if (s->len + n > s->cap) {
        size_t nc = s->cap ? s->cap * 2 : (1u << 20);
        while (nc < s->len + n) nc *= 2;
        s->bytes = (unsigned char *)realloc(s->bytes, nc);
        s->cap = nc;
    }
    memcpy(s->bytes + s->len, d, n);
    s->len += n;
    if (s->nf == s->fcap) {
        size_t nc = s->fcap ? s->fcap * 2 : 64;
        s->flen = (unsigned *)realloc(s->flen, nc * sizeof(unsigned));
        s->st = (Task3FrameStats *)realloc(s->st, nc * sizeof(Task3FrameStats));
        s->fcap = nc;
    }
    s->flen[s->nf] = n;
    if (st) s->st[s->nf] = *st;
    else memset(&s->st[s->nf], 0, sizeof(Task3FrameStats));
    s->nf++;
}

/* Feed one byte chunk and drain every complete frame the encoder emits.
 * Returns 0 when the chunk was accepted and the drain reached
 * VO_ERR_INPUT_BUFFER_SMALL (or no frame was pending). */
static int t3_feed_drain(VO_HANDLE h, const unsigned char *chunk, unsigned clen,
                         T3Sink *sink)
{
    VO_CODECBUFFER in;
    memset(&in, 0, sizeof(in));
    in.Buffer = (VO_PBYTE)chunk;
    in.Length = clen;
    if (g_api.SetInputData(h, &in) != VO_ERR_NONE)
        return -1;
    for (;;) {
        unsigned char obuf[65536];
        VO_CODECBUFFER ob;
        VO_AUDIO_OUTPUTINFO info;
        Task3FrameStats st;
        unsigned rc;
        memset(&ob, 0, sizeof(ob));
        memset(&info, 0, sizeof(info));
        memset(&st, 0, sizeof(st));
        ob.Buffer = obuf;
        ob.Length = sizeof(obuf);
        rc = g_api.GetOutputData(h, &ob, &info);
        Task3GetLastStats(h, &st);
        if (rc == VO_ERR_NONE) {
            t3_sink_add(sink, obuf, ob.Length, &st);
            continue;
        }
        if (rc == VO_ERR_INPUT_BUFFER_SMALL)
            return 0;
        return (int)rc;
    }
}

/* Walk one direct frame and assert the universal structural invariants.
 * The priming first frame may carry an empty spectrum (coeff_checked==0);
 * rich-frame coefficient coverage is asserted by the callers. */
static int t3_check_frame(const T3Frame *fr, int adts, T3rWalk *wout)
{
    T3rWalk w;
    T3rAdts ad;
    int rc = t3r_walk_frame(fr->b, fr->len, adts, &fr->st, &w);
    if (wout) *wout = w;
    TASK_CHECK(rc == 0);
    TASK_CHECK(w.walk_ok);
    TASK_CHECK(w.reader_err == 0);
    TASK_CHECK(w.n_audio_elements == 2);
    TASK_CHECK(w.order_ok);
    TASK_CHECK(w.sce_tag == 0 && w.cpe_tag == 0);
    TASK_CHECK(w.cpe_common_window == 1);
    TASK_CHECK(w.end_count == 1);
    TASK_CHECK(w.final_bitpos == w.raw_bits);
    TASK_CHECK(w.coeff_checked_channels == 3);
    TASK_CHECK(w.coeff_mismatches == 0);
    if (adts) {
        TASK_CHECK(t3r_parse_adts(fr->b, fr->len, &ad) == 0);
        TASK_CHECK(ad.sync == 0xFFF);
        TASK_CHECK(ad.profile == 1);   /* AAC-LC */
        TASK_CHECK(ad.sfi == 3);       /* 48 kHz */
        TASK_CHECK(ad.cfg == 3);        /* fixed 3.0 */
        TASK_CHECK((unsigned)ad.frame_len == fr->len);
    }
    return 0;
}

/* ================================================================ ELEMENTS */

static int case_el_two_elements(void)
{
    VO_HANDLE h = t3_open(144000, 1);
    T3Frame fr;
    T3rWalk w;
    long totalChecked = 0;
    int f;
    TASK_CHECK(h != 0);
    for (f = 0; f < 12; f++) {
        int16_t pcm[T3_FRAME_SAMPLES * T3_CHANNELS];
        t3_fill_stream(f, pcm);
        TASK_CHECK(t3_encode_one(h, pcm, &fr) == VO_ERR_NONE);
        TASK_CHECK(fr.len > 9 && fr.b[0] == 0xFF && (fr.b[1] & 0xF6) == 0xF0);
        TASK_CHECK(t3_check_frame(&fr, 1, &w) == 0);
        totalChecked += w.coeff_checked;
        /* the observation snapshot must describe the same access unit */
        TASK_CHECK(fr.st.valid && fr.st.frame_index == f + 1);
        TASK_CHECK(fr.st.adts_used == 1);
        TASK_CHECK(fr.st.raw_bits == (int)fr.len * 8 - 56);
        /* SCE is C (channel 0) and CPE is L/R (channels 1,2): the reader
         * already cross-checked all three quant spectra over encoded lines. */
        TASK_CHECK(fr.st.sfb_cnt[0] > 0 && fr.st.sfb_cnt[1] > 0 &&
                   fr.st.sfb_cnt[2] > 0);
    }
    /* beyond the priming frame, real spectra are traversed and compared */
    TASK_CHECK(totalChecked > 20000);
    t3_close(h);
    printf("  elements/two_elements: 12 frames fully walked; %ld encoded coefficients cross-checked, 0 mismatches\n",
           totalChecked);
    return 0;
}

static int case_el_raw_identity(void)
{
    VO_HANDLE hr = t3_open(144000, 0);
    VO_HANDLE ha = t3_open(144000, 1);
    int f;
    TASK_CHECK(hr != 0 && ha != 0);
    for (f = 0; f < 8; f++) {
        int16_t pcm[T3_FRAME_SAMPLES * T3_CHANNELS];
        T3Frame fr, fa;
        t3_fill_swap(0, f, pcm);
        TASK_CHECK(t3_encode_one(hr, pcm, &fr) == VO_ERR_NONE);
        TASK_CHECK(t3_encode_one(ha, pcm, &fa) == VO_ERR_NONE);
        /* raw output is exactly the ADTS access unit minus its 7-byte header */
        TASK_CHECK(fr.len + 7 == fa.len);
        TASK_CHECK(memcmp(fr.b, fa.b + 7, fr.len) == 0);
        /* raw carries the same two audio elements and spectra */
        {
            T3rWalk w;
            TASK_CHECK(t3r_walk_frame(fr.b, fr.len, 0, &fr.st, &w) == 0);
            TASK_CHECK(w.walk_ok && w.n_audio_elements == 2 && w.order_ok &&
                       w.coeff_mismatches == 0 && w.end_count == 1);
        }
        /* and the ADTS frame's raw payload is independently consistent */
        TASK_CHECK(t3_check_frame(&fa, 1, NULL) == 0);
    }
    t3_close(hr); t3_close(ha);
    printf("  elements/raw_identity: 8 frames raw == ADTS payload, same elements\n");
    return 0;
}

static int case_el_independent_window(void)
{
    VO_HANDLE h = t3_open(144000, 1);
    int f, cDiff = 0, btDiff = 0, frames = 40;
    TASK_CHECK(h != 0);
    for (f = 0; f < frames; f++) {
        int16_t pcm[T3_FRAME_SAMPLES * T3_CHANNELS];
        T3Frame fr;
        T3rWalk w;
        t3_fill_stagger(f, pcm);
        TASK_CHECK(t3_encode_one(h, pcm, &fr) == VO_ERR_NONE);
        TASK_CHECK(t3r_walk_frame(fr.b, fr.len, 1, &fr.st, &w) == 0);
        TASK_CHECK(w.walk_ok && w.coeff_mismatches == 0);
        /* L and R remain the synchronized stereo pair every frame */
        TASK_CHECK(fr.st.window_seq[1] == fr.st.window_seq[2]);
        TASK_CHECK(fr.st.grouping_mask[1] == fr.st.grouping_mask[2]);
        TASK_CHECK(w.parsed_block_type[1] == w.parsed_block_type[2]);
        /* C keeps its own switching / grouping history */
        if (fr.st.window_seq[0] != fr.st.window_seq[1]) cDiff++;
        if (w.parsed_block_type[0] != w.parsed_block_type[1]) btDiff++;
    }
    /* the staggered schedules must produce observable independent decisions */
    TASK_CHECK(cDiff >= 8);
    TASK_CHECK(btDiff >= 5);
    t3_close(h);
    printf("  elements/independent_window: %d frames; C!=L/R window in %d frames, "
           "parsed block type differs in %d; L==R always\n", frames, cDiff, btDiff);
    return 0;
}

/* ================================================================= BUDGET */

static int case_bg_ledger(void)
{
    enum { NF = 30, B = 128000, SR = 48000 };
    VO_HANDLE h = t3_open(B, 1);
    T3Ledger L;
    int f;
    TASK_CHECK(h != 0);
    t3l_init(&L, B, SR);
    TASK_CHECK(L.cap == 8 * ((6144 * 3 - (int)((int64_t)B * 1024 / SR)) / 8));
    /* floor(128000*1024/48000)=2730; 8*floor((18432-2730)/8)=15696 */
    TASK_CHECK(L.cap == 15696);
    for (f = 0; f < NF; f++) {
        int16_t pcm[T3_FRAME_SAMPLES * T3_CHANNELS];
        T3Frame fr;
        uint64_t rem; int ab, abits, rin, ceilv, rout;
        int rawBits;
        t3_fill_stream(f, pcm);
        TASK_CHECK(t3_encode_one(h, pcm, &fr) == VO_ERR_NONE);
        rawBits = (int)fr.len * 8 - 56; /* ADTS header excluded */
        rout = t3l_step(&L, B, SR, rawBits, &rem, &ab, &abits, &rin, &ceilv);

        TASK_CHECK(fr.st.valid);
        TASK_CHECK((uint64_t)fr.st.phase_remainder == rem);
        TASK_CHECK(fr.st.avg_bytes == ab);
        TASK_CHECK(fr.st.avg_bits == abits && abits == ab * 8);
        TASK_CHECK(fr.st.avg_floor_bits == L.avgFloor);
        TASK_CHECK(fr.st.res_cap == L.cap);
        TASK_CHECK(fr.st.res_in == rin);
        TASK_CHECK(fr.st.frame_ceiling == ceilv);
        TASK_CHECK(fr.st.frame_ceiling ==
                   (abits + rin > 18432 ? 18432 : abits + rin));
        TASK_CHECK(fr.st.raw_bits == rawBits);
        TASK_CHECK(fr.st.res_out == rout);
        TASK_CHECK(fr.st.res_out >= 0 && fr.st.res_out <= fr.st.res_cap);
        TASK_CHECK(t3_check_frame(&fr, 1, NULL) == 0);
    }
    t3_close(h);
    printf("  budget/ledger: %d frames at %d bps; phase/avg/reservoir/ceiling matched independent ledger\n",
           NF, B);
    return 0;
}

static int case_bg_rate_bounds(void)
{
    static const int rates[] = { 96000, 144000, 288000 };
    unsigned r;
    for (r = 0; r < sizeof(rates) / sizeof(rates[0]); r++) {
        int B = rates[r];
        VO_HANDLE h = t3_open(B, 1);
        T3Ledger L;
        T3Frame fr;
        int16_t pcm[T3_FRAME_SAMPLES * T3_CHANNELS];
        uint64_t rem; int ab, abits, rin, ceilv, rout, rawBits;
        TASK_CHECK(h != 0);
        t3l_init(&L, B, 48000);
        /* cap formula exactly as specified */
        TASK_CHECK(L.avgFloor == (int)((int64_t)B * 1024 / 48000));
        TASK_CHECK(L.cap == 8 * ((6144 * 3 - L.avgFloor) / 8));
        TASK_CHECK(L.cap >= 0 && L.cap <= 18432);
        t3_fill_swap(2, 0, pcm);
        TASK_CHECK(t3_encode_one(h, pcm, &fr) == VO_ERR_NONE);
        rawBits = (int)fr.len * 8 - 56;
        rout = t3l_step(&L, B, 48000, rawBits, &rem, &ab, &abits, &rin, &ceilv);
        /* first frame: reservoir starts at cap -> available ceiling is the
         * average plus the full cap, clamped to 18432 for every allowed rate */
        TASK_CHECK(fr.st.res_cap == L.cap);
        TASK_CHECK(fr.st.res_in == L.cap);
        TASK_CHECK(fr.st.frame_ceiling == 18432);
        TASK_CHECK(fr.st.avg_bits == abits);
        TASK_CHECK(fr.st.res_out == rout);
        TASK_CHECK(fr.st.res_out >= 0 && fr.st.res_out <= L.cap);
        TASK_CHECK(t3_check_frame(&fr, 1, NULL) == 0);
        /* explicit boundary constants from the task */
        if (B == 96000)  { TASK_CHECK(L.avgFloor == 2048 && L.cap == 16384 && ab == 256); }
        if (B == 144000) { TASK_CHECK(L.avgFloor == 3072 && L.cap == 15360 && ab == 384); }
        if (B == 288000){ TASK_CHECK(L.avgFloor == 6144 && L.cap == 12288 && ab == 768); }
        t3_close(h);
    }
    printf("  budget/rate_bounds: 96k/144k/288k cap and first-frame ceiling exact\n");
    return 0;
}

/* Run one swap scenario and accumulate late-frame evidence. */
typedef struct {
    long long cap0, cap1, dyn0, dyn1, nz0, nz12, abs0, abs12;
    int bindFrames, walkFail, mis, ledgerFail, frames;
} SwapAgg;

static void swap_run(int scenario, int B, int nf, SwapAgg *a)
{
    VO_HANDLE h = t3_open(B, 1);
    T3Ledger L;
    int f;
    memset(a, 0, sizeof(*a));
    t3l_init(&L, B, 48000);
    if (!h) { a->walkFail = -1; return; }
    for (f = 0; f < nf; f++) {
        int16_t pcm[T3_FRAME_SAMPLES * T3_CHANNELS];
        T3Frame fr;
        T3rWalk w;
        uint64_t rem; int ab, abits, rin, ceilv, rout, rawBits;
        t3_fill_swap(scenario, f, pcm);
        if (t3_encode_one(h, pcm, &fr) != VO_ERR_NONE) { a->walkFail++; continue; }
        rawBits = (int)fr.len * 8 - 56;
        rout = t3l_step(&L, B, 48000, rawBits, &rem, &ab, &abits, &rin, &ceilv);
        if ((uint64_t)fr.st.phase_remainder != rem || fr.st.res_out != rout ||
            fr.st.frame_ceiling != ceilv)
            a->ledgerFail++;
        if (t3r_walk_frame(fr.b, fr.len, 1, &fr.st, &w) != 0 ||
            !w.walk_ok || w.coeff_mismatches) {
            a->walkFail++; a->mis += w.coeff_mismatches;
        }
        if (f >= nf - 12) {
            a->cap0 += fr.st.dyn_cap[0]; a->cap1 += fr.st.dyn_cap[1];
            a->dyn0 += fr.st.dyn_bits[0]; a->dyn1 += fr.st.dyn_bits[1];
            a->nz0 += fr.st.quant_nonzero[0];
            a->nz12 += fr.st.quant_nonzero[1] + fr.st.quant_nonzero[2];
            a->abs0 += fr.st.quant_abssum[0];
            a->abs12 += fr.st.quant_abssum[1] + fr.st.quant_abssum[2];
            if (fr.st.quant_iters[0] > 1 || fr.st.quant_iters[1] > 1 ||
                fr.st.quant_iters[2] > 1)
                a->bindFrames++;
        }
        a->frames++;
    }
    t3_close(h);
}

static int case_bg_swap_transfer(void)
{
    SwapAgg a, b;
    /* Low end of the supported range keeps the budget tight enough that the
     * PE-weighted allocation actually drives the global-gain quantizer. */
    swap_run(0, 96000, 24, &a); /* C complex, L/R quiet */
    swap_run(1, 96000, 24, &b); /* C quiet, L/R complex (exchanged) */

    TASK_CHECK(a.walkFail == 0 && b.walkFail == 0);
    TASK_CHECK(a.mis == 0 && b.mis == 0);
    TASK_CHECK(a.ledgerFail == 0 && b.ledgerFail == 0);
    TASK_CHECK(a.frames == 24 && b.frames == 24);

    /* Dynamic budget follows real PE demand: the element share flips with
     * the exchanged complexity instead of a fixed 1:2 split.  S0 puts the
     * single center element ahead of the whole L/R pair; S1 puts the pair
     * far ahead of the quiet center. */
    printf("  swap S0(Cx/LRq) late sums: cap C=%lld CPE=%lld dyn C=%lld CPE=%lld nz C=%lld LR=%lld abs C=%lld LR=%lld bind=%d\n",
           a.cap0, a.cap1, a.dyn0, a.dyn1, a.nz0, a.nz12, a.abs0, a.abs12, a.bindFrames);
    printf("  swap S1(Cq/LRx) late sums: cap C=%lld CPE=%lld dyn C=%lld CPE=%lld nz C=%lld LR=%lld abs C=%lld LR=%lld bind=%d\n",
           b.cap0, b.cap1, b.dyn0, b.dyn1, b.nz0, b.nz12, b.abs0, b.abs12, b.bindFrames);

    TASK_CHECK(a.cap0 * 2 > 3 * a.cap1);   /* C element gets a clear majority */
    TASK_CHECK(b.cap1 > 2 * b.cap0);       /* pair owns it after the swap */
    /* The allocation reaches the quantizer: the demanding side keeps more
     * dynamic bits and more nonzero encoded coefficients.  In S0 the one
     * center channel out-accounts both quiet L/R channels combined. */
    TASK_CHECK(a.dyn0 * 4 > 5 * a.dyn1);
    TASK_CHECK(a.nz0 > a.nz12);
    TASK_CHECK(a.abs0 > 0);
    TASK_CHECK(b.dyn1 > 3 * b.dyn0);
    TASK_CHECK(b.nz12 > 5 * b.nz0);
    TASK_CHECK(b.abs12 > 2 * b.abs0);
    /* Tight-budget rate control really re-quantizes (gain loop iterates) on
     * the demanding side in the exchanged scenario. */
    TASK_CHECK(b.bindFrames >= 8);
    /* The shared reservoir is cross-checked per frame via the independent
     * ledger in swap_run (ledgerFail must be zero). */
    printf("  budget/swap_transfer: PE-driven cap flip and quantization transfer verified\n");
    return 0;
}

static int case_bg_pressure(void)
{
    /* All three channels complex at the tight rate, plus the top rate. */
    struct { int B; int nf; int scenario; } cfg[] = {
        { 96000, 24, 2 }, { 288000, 12, 2 }
    };
    unsigned c;
    for (c = 0; c < sizeof(cfg) / sizeof(cfg[0]); c++) {
        VO_HANDLE h = t3_open(cfg[c].B, 1);
        T3Ledger L;
        int f, bind = 0;
        TASK_CHECK(h != 0);
        t3l_init(&L, cfg[c].B, 48000);
        for (f = 0; f < cfg[c].nf; f++) {
            int16_t pcm[T3_FRAME_SAMPLES * T3_CHANNELS];
            T3Frame fr; T3rWalk w;
            uint64_t rem; int ab, abits, rin, ceilv, rout, rawBits;
            t3_fill_swap(cfg[c].scenario, f, pcm);
            TASK_CHECK(t3_encode_one(h, pcm, &fr) == VO_ERR_NONE);
            rawBits = (int)fr.len * 8 - 56;
            rout = t3l_step(&L, cfg[c].B, 48000, rawBits, &rem, &ab, &abits,
                            &rin, &ceilv);
            TASK_CHECK(fr.st.res_out == rout && fr.st.frame_ceiling == ceilv);
            TASK_CHECK(fr.st.raw_bits <= fr.st.frame_ceiling);
            TASK_CHECK(t3r_walk_frame(fr.b, fr.len, 1, &fr.st, &w) == 0);
            TASK_CHECK(w.walk_ok && w.n_audio_elements == 2 &&
                       w.coeff_mismatches == 0 && w.end_count == 1);
            TASK_CHECK(fr.st.redist_rounds >= 0 && fr.st.redist_rounds < 8);
            if (fr.st.quant_iters[0] > 1 || fr.st.quant_iters[1] > 1 ||
                fr.st.quant_iters[2] > 1) bind++;
        }
        printf("  budget/pressure B=%d frames=%d gain-loop frames=%d\n",
               cfg[c].B, cfg[c].nf, bind);
        /* The tight rate must actually exercise in-loop re-quantization;
         * the top rate has ample budget and should stay transparent. */
        if (cfg[c].B <= 96000)
            TASK_CHECK(bind >= 2);
        t3_close(h);
    }
    printf("  budget/pressure: no truncation/drop under full-complexity load\n");
    return 0;
}

/* ================================================================= STREAM */

static int case_st_chunked(void)
{
    enum { NF = 48 };
    size_t pcmBytes = (size_t)NF * T3_FRAME_SAMPLES * T3_CHANNELS * sizeof(int16_t);
    unsigned char *pcm = (unsigned char *)malloc(pcmBytes);
    static const unsigned chunkSizes[] = {
        2, 6, 10, 14, 22, 30, 48, 64, 128, 256, 512, 8, 96, 200, 4096
    };
    VO_HANDLE hc, hw;
    T3Sink sc, sw;
    size_t off = 0;
    unsigned ci = 0;
    int f;
    TASK_CHECK(pcm != 0);
    for (f = 0; f < NF; f++)
        t3_fill_stream(f, (int16_t *)(pcm + (size_t)f * T3_FRAME_SAMPLES *
                                       T3_CHANNELS * sizeof(int16_t)));
    hc = t3_open(144000, 1);
    hw = t3_open(144000, 1);
    TASK_CHECK(hc != 0 && hw != 0);
    t3_sink_init(&sc); t3_sink_init(&sw);

    /* irregular even-byte fragments, each slice sample-aligned (even sizes) */
    while (off < pcmBytes) {
        unsigned want = chunkSizes[ci % (sizeof(chunkSizes) / sizeof(chunkSizes[0]))];
        unsigned clen = (unsigned)((pcmBytes - off < want) ? (pcmBytes - off) : want);
        TASK_CHECK((clen & 1u) == 0);
        TASK_CHECK(t3_feed_drain(hc, pcm + off, clen, &sc) == 0);
        off += clen; ci++;
    }
    /* the same complete input in one SetInputData call */
    TASK_CHECK(t3_feed_drain(hw, pcm, (unsigned)pcmBytes, &sw) == 0);

    TASK_CHECK(sc.nf == (size_t)NF);
    TASK_CHECK(sw.nf == (size_t)NF);
    TASK_CHECK(sc.len == sw.len && memcmp(sc.bytes, sw.bytes, sc.len) == 0);

    /* walk every chunk-produced frame using its recorded boundaries/stats */
    {
        size_t pos = 0;
        for (f = 0; f < NF; f++) {
            T3rWalk w;
            unsigned fl = sc.flen[f];
            TASK_CHECK(pos + fl <= sc.len);
            TASK_CHECK(t3r_walk_frame(sc.bytes + pos, fl, 1, &sc.st[f], &w) == 0);
            TASK_CHECK(w.walk_ok && w.adts_ok && w.n_audio_elements == 2 &&
                       w.order_ok && w.coeff_mismatches == 0);
            pos += fl;
        }
        TASK_CHECK(pos == sc.len);
    }
    t3_close(hc); t3_close(hw);
    t3_sink_free(&sc); t3_sink_free(&sw);
    free(pcm);
    printf("  stream/chunked: %d frames via irregular even chunks == bulk; all walked\n", NF);
    return 0;
}

static int case_st_tail(void)
{
    enum { NF = 12 };
    VO_HANDLE h = t3_open(144000, 1);
    int f;
    T3Sink sink;
    TASK_CHECK(h != 0);
    t3_sink_init(&sink);
    for (f = 0; f < NF; f++) {
        int16_t pcm[T3_FRAME_SAMPLES * T3_CHANNELS];
        T3Frame fr;
        t3_fill_stream(f, pcm);
        TASK_CHECK(t3_encode_one(h, pcm, &fr) == VO_ERR_NONE);
        t3_sink_add(&sink, fr.b, fr.len, &fr.st);
    }
    TASK_CHECK(sink.nf == NF);

    /* partial tail: 137 interleaved frames per channel (822 bytes), never a
     * complete 1024*3 frame -> must buffer and return INPUT_BUFFER_SMALL. */
    {
        int16_t tail[137 * T3_CHANNELS];
        VO_CODECBUFFER in;
        VO_CODECBUFFER ob;
        VO_AUDIO_OUTPUTINFO info;
        unsigned char obuf[65536];
        memset(tail, 0, sizeof(tail));
        memset(&in, 0, sizeof(in)); memset(&ob, 0, sizeof(ob));
        memset(&info, 0, sizeof(info));
        in.Buffer = (VO_PBYTE)tail;
        in.Length = sizeof(tail);
        TASK_CHECK(g_api.SetInputData(h, &in) == VO_ERR_NONE);
        ob.Buffer = obuf; ob.Length = sizeof(obuf);
        TASK_CHECK(g_api.GetOutputData(h, &ob, &info) == VO_ERR_INPUT_BUFFER_SMALL);
        TASK_CHECK(ob.Length == 0);
        TASK_CHECK(sink.nf == NF); /* no tail frame emitted */
    }

    /* split one complete frame across two even chunks on a FRESH handle
     * (the handle above was used for the partial-tail rule), and verify the
     * assembled frame is byte-identical to a direct encode of frame 12 with
     * the same 0..11 history. */
    {
        int16_t framePcm[T3_FRAME_SAMPLES * T3_CHANNELS];
        unsigned char *fb = (unsigned char *)framePcm;
        unsigned total = sizeof(framePcm); /* 6144 */
        unsigned split = 1000;            /* even byte boundary */
        VO_HANDLE hd = t3_open(144000, 1);
        VO_HANDLE hs = t3_open(144000, 1);
        T3Frame direct;
        T3Sink sk;
        int i;
        TASK_CHECK(hd != 0 && hs != 0);
        t3_sink_init(&sk);
        /* advance both handles through frames 0..11 so histories match */
        for (i = 0; i < NF; i++) {
            int16_t p[T3_FRAME_SAMPLES * T3_CHANNELS];
            T3Frame fr;
            t3_fill_stream(i, p);
            TASK_CHECK(t3_encode_one(hd, p, &fr) == VO_ERR_NONE);
            TASK_CHECK(t3_encode_one(hs, p, &fr) == VO_ERR_NONE);
        }
        t3_fill_stream(NF, framePcm);
        TASK_CHECK(t3_encode_one(hd, framePcm, &direct) == VO_ERR_NONE);

        TASK_CHECK((split & 1u) == 0 && (total - split) % 2 == 0);
        TASK_CHECK(t3_feed_drain(hs, fb, split, &sk) == 0);
        TASK_CHECK(sk.nf == 0); /* first fragment alone is incomplete */
        TASK_CHECK(t3_feed_drain(hs, fb + split, total - split, &sk) == 0);
        TASK_CHECK(sk.nf == 1);
        TASK_CHECK(sk.flen[0] == direct.len);
        TASK_CHECK(memcmp(sk.bytes, direct.b, direct.len) == 0);
        t3_sink_free(&sk);
        t3_close(hd);
        t3_close(hs);
    }

    t3_close(h);
    t3_sink_free(&sink);
    printf("  stream/tail: partial tail buffered (SMALL, 0 bytes); split-frame assembly byte-exact\n");
    return 0;
}

static int case_st_bulk(void)
{
    enum { NF = 36 };
    size_t pcmBytes = (size_t)NF * T3_FRAME_SAMPLES * T3_CHANNELS * sizeof(int16_t);
    unsigned char *pcm = (unsigned char *)malloc(pcmBytes);
    VO_HANDLE hb = t3_open(144000, 1);
    VO_HANDLE hp = t3_open(144000, 1);
    T3Sink sb, sp;
    int f;
    TASK_CHECK(pcm && hb && hp);
    t3_sink_init(&sb); t3_sink_init(&sp);
    for (f = 0; f < NF; f++)
        t3_fill_stagger(f, (int16_t *)(pcm + (size_t)f * T3_FRAME_SAMPLES *
                                        T3_CHANNELS * sizeof(int16_t)));
    /* whole multi-frame input in a single SetInputData, drained repeatedly */
    TASK_CHECK(t3_feed_drain(hb, pcm, (unsigned)pcmBytes, &sb) == 0);
    /* same frames fed one at a time */
    for (f = 0; f < NF; f++) {
        T3Frame fr;
        int16_t *p = (int16_t *)(pcm + (size_t)f * T3_FRAME_SAMPLES *
                                  T3_CHANNELS * sizeof(int16_t));
        TASK_CHECK(t3_encode_one(hp, p, &fr) == VO_ERR_NONE);
        t3_sink_add(&sp, fr.b, fr.len, &fr.st);
    }
    TASK_CHECK(sb.nf == (size_t)NF && sp.nf == (size_t)NF);
    TASK_CHECK(sb.len == sp.len && memcmp(sb.bytes, sp.bytes, sb.len) == 0);
    for (f = 0; f < NF; f++) {
        T3rWalk w;
        size_t pos = 0; unsigned fl = sb.flen[f];
        for (int k = 0; k < f; k++) pos += sb.flen[k];
        TASK_CHECK(t3r_walk_frame(sb.bytes + pos, fl, 1, &sb.st[f], &w) == 0);
        TASK_CHECK(w.walk_ok && w.coeff_mismatches == 0);
    }
    t3_close(hb); t3_close(hp);
    t3_sink_free(&sb); t3_sink_free(&sp);
    free(pcm);
    printf("  stream/bulk: %d frames in one SetInputData == per-frame feed\n", NF);
    return 0;
}

static int case_st_two_instances(void)
{
    enum { NF = 24 };
    VO_HANDLE ha = t3_open(144000, 1);   /* stream program */
    VO_HANDLE hb = t3_open(192000, 1);   /* stagger program, different rate */
    VO_HANDLE ha2 = t3_open(144000, 1);
    VO_HANDLE hb2 = t3_open(192000, 1);
    T3Sink ail, bil, aso, bso;
    int f;
    TASK_CHECK(ha && hb && ha2 && hb2);
    t3_sink_init(&ail); t3_sink_init(&bil);
    t3_sink_init(&aso); t3_sink_init(&bso);
    /* interleave use of the two live instances frame by frame */
    for (f = 0; f < NF; f++) {
        int16_t pa[T3_FRAME_SAMPLES * T3_CHANNELS];
        int16_t pb[T3_FRAME_SAMPLES * T3_CHANNELS];
        T3Frame fa, fb;
        t3_fill_stream(f, pa);
        t3_fill_stagger(f, pb);
        TASK_CHECK(t3_encode_one(ha, pa, &fa) == VO_ERR_NONE);
        TASK_CHECK(t3_encode_one(hb, pb, &fb) == VO_ERR_NONE);
        t3_sink_add(&ail, fa.b, fa.len, &fa.st);
        t3_sink_add(&bil, fb.b, fb.len, &fb.st);
    }
    /* solo runs with identical programs */
    for (f = 0; f < NF; f++) {
        int16_t pa[T3_FRAME_SAMPLES * T3_CHANNELS];
        int16_t pb[T3_FRAME_SAMPLES * T3_CHANNELS];
        T3Frame fa, fb;
        t3_fill_stream(f, pa);
        t3_fill_stagger(f, pb);
        TASK_CHECK(t3_encode_one(ha2, pa, &fa) == VO_ERR_NONE);
        TASK_CHECK(t3_encode_one(hb2, pb, &fb) == VO_ERR_NONE);
        t3_sink_add(&aso, fa.b, fa.len, &fa.st);
        t3_sink_add(&bso, fb.b, fb.len, &fb.st);
    }
    TASK_CHECK(ail.len == aso.len && memcmp(ail.bytes, aso.bytes, ail.len) == 0);
    TASK_CHECK(bil.len == bso.len && memcmp(bil.bytes, bso.bytes, bil.len) == 0);
    /* the two instances really carry different programs/rates */
    TASK_CHECK(ail.len != bil.len || memcmp(ail.bytes, bil.bytes,
                                           ail.len < bil.len ? ail.len : bil.len) != 0);
    TASK_CHECK(ail.nf == NF && bil.nf == NF);
    {
        T3rWalk w;
        T3rAdts ad;
        TASK_CHECK(t3r_walk_frame(ail.bytes, ail.flen[0], 1, &ail.st[0], &w) == 0 &&
                   w.adts_ok);
        TASK_CHECK(t3r_parse_adts(ail.bytes, ail.flen[0], &ad) == 0 && ad.cfg == 3);
        TASK_CHECK(t3r_walk_frame(bil.bytes, bil.flen[0], 1, &bil.st[0], &w) == 0 &&
                   w.adts_ok);
        TASK_CHECK(t3r_parse_adts(bil.bytes, bil.flen[0], &ad) == 0 && ad.cfg == 3);
    }
    t3_close(ha); t3_close(hb); t3_close(ha2); t3_close(hb2);
    t3_sink_free(&ail); t3_sink_free(&bil); t3_sink_free(&aso); t3_sink_free(&bso);
    printf("  stream/two_instances: interleaved == solo for both; isolated; cfg=3\n");
    return 0;
}

static int case_st_legacy_bytes(void)
{
    /* Mono and stereo legacy paths must keep their original bytes for the
     * deterministic t3_fill_legacy() pattern captured from the pristine
     * encoder in task_support/golden_data.h.  The 1/2-channel encode path
     * is the unchanged legacy implementation. */
    struct { int ch; int br; const unsigned char *gold; unsigned glen; const char *tag; } cfg[] = {
        { 1, 64000,  t3_golden_mono,   t3_golden_mono_LEN,   "mono" },
        { 2, 128000, t3_golden_stereo, t3_golden_stereo_LEN, "stereo" }
    };
    unsigned c;
    for (c = 0; c < sizeof(cfg) / sizeof(cfg[0]); c++) {
        VO_HANDLE h = t3_open_ch(cfg[c].ch, cfg[c].br, 1);
        T3Sink sink;
        int f;
        TASK_CHECK(h != 0);
        t3_sink_init(&sink);
        for (f = 0; f < 24; f++) {
            int16_t pcm[T3_FRAME_SAMPLES * 2];
            T3Frame fr;
            t3_fill_legacy(cfg[c].ch, f, pcm);
            memset(&fr, 0, sizeof(fr));
            TASK_CHECK(t3_encode_one_ch(h, pcm, cfg[c].ch, &fr) == VO_ERR_NONE);
            TASK_CHECK(fr.rc == VO_ERR_NONE && fr.len > 9);
            t3_sink_add(&sink, fr.b, fr.len, &fr.st);
        }
        TASK_CHECK(sink.nf == 24);
        TASK_CHECK(sink.len == cfg[c].glen);
        TASK_CHECK(memcmp(sink.bytes, cfg[c].gold, cfg[c].glen) == 0);
        t3_sink_free(&sink);
        t3_close(h);
        printf("  stream/legacy_%s: 24 frames byte-identical to pristine golden (%u bytes)\n",
               cfg[c].tag, cfg[c].glen);
    }
    return 0;
}

/* ------------------------------------------------------------- registry --- */

const struct task_case task_cases[] = {
    { "elements", "two_elements_full_reader_walk", case_el_two_elements },
    { "elements", "raw_output_same_elements",       case_el_raw_identity },
    { "elements", "independent_center_window",      case_el_independent_window },
    { "budget",   "phase_reservoir_ledger",        case_bg_ledger },
    { "budget",   "rate_cap_formula_bounds",       case_bg_rate_bounds },
    { "budget",   "swap_complexity_transfer",       case_bg_swap_transfer },
    { "budget",   "pressure_no_truncation",         case_bg_pressure },
    { "stream",   "irregular_even_chunking",       case_st_chunked },
    { "stream",   "tail_rules_and_split_frame",     case_st_tail },
    { "stream",   "full_bulk_input",               case_st_bulk },
    { "stream",   "two_interleaved_instances",      case_st_two_instances },
    { "stream",   "legacy_mono_stereo_bytes",       case_st_legacy_bytes },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
