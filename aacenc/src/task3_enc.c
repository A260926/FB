/*
 * task3_enc.c - fixed 3.0-layout AAC-LC encoder path.
 *
 * One access unit carries, in order:
 *   SCE (element id 0, instance tag 0) -> center channel (input interleaved
 *   channel index 0, stride 3) with its own MDCT / block switching /
 *   threshold history;
 *   CPE (element id 1, instance tag 0) -> left/right (input indices 1,2),
 *   running the unchanged stereo rules: synchronized common window, shared
 *   grouping and M/S stereo processing.
 *
 * The two elements share one exact 64-bit phase average budget, one real
 * bit reservoir and one per-frame ceiling.  Dynamic element allocation is
 * driven by the frame's raw perceptual entropy; quantization uses the
 * standard VisualOn threshold adaptation / scale-factor estimation /
 * global-gain rate loop, with an in-frame tightening re-quantization if the
 * ceiling would be exceeded.  The frame tail (one fill settlement, one
 * ID_END and byte alignment) is written exactly once.
 *
 * The legacy mono/stereo implementation in aacenc_core.c is not modified in
 * behaviour; this file is only selected for nChannelsOut == 3.
 */

#include <string.h>
#include <stdlib.h>
#include <stdint.h>

#include "voAAC.h"
#include "basic_op.h"
#include "oper_32b.h"
#include "task3_enc.h"
#include "bitenc.h"
#include "stat_bits.h"
#include "sf_estim.h"
#include "dyn_bits.h"
#include "quantize.h"
#include "line_pe.h"
#include "adj_thr.h"
#include "psy_main.h"
#include "block_switch.h"
#include "pre_echo_control.h"
#include "tns_func.h"
#include "aac_rom.h"
#include "memalign.h"

/* -----------------------------------------------------------------------
 * small helpers
 * --------------------------------------------------------------------- */

static int32_t t3_clampi(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* Same max-value-in-SFB scan as qc_main.c's static helper. */
static Word16 t3_calc_max_value(Word16 sfbCnt,
                               Word16 maxSfbPerGroup,
                               Word16 sfbPerGroup,
                               Word16 *sfbOffset,
                               Word16 *quantSpectrum,
                               UWord16 *maxValueInSfb)
{
    Word16 sfbOffs, sfb;
    Word16 maxValueAll = 0;

    for (sfbOffs = 0; sfbOffs < sfbCnt; sfbOffs += sfbPerGroup) {
        for (sfb = 0; sfb < maxSfbPerGroup; sfb++) {
            Word16 line;
            Word16 maxThis = 0;
            for (line = sfbOffset[sfbOffs + sfb];
                 line < sfbOffset[sfbOffs + sfb + 1]; line++) {
                Word16 absVal = abs_s(quantSpectrum[line]);
                maxThis = max(maxThis, absVal);
            }
            maxValueInSfb[sfbOffs + sfb] = maxThis;
            maxValueAll = max(maxValueAll, maxThis);
        }
    }
    return maxValueAll;
}

static void t3_collect_channel_stats(Task3Enc *t, int globalCh,
                                    PSY_OUT_CHANNEL *pc, QC_OUT_CHANNEL *qc,
                                    int iters)
{
    Task3FrameStats *st = &t->stats;
    int i;
    int nz = 0, asum = 0;

    st->quant_iters[globalCh] = iters;
    st->global_gain[globalCh] = qc->globalGain;
    st->window_seq[globalCh] = pc->windowSequence;
    st->grouping_mask[globalCh] = pc->groupingMask;
    st->sfb_cnt[globalCh] = pc->sfbCnt;
    st->sfb_per_group[globalCh] = pc->sfbPerGroup;
    st->max_sfb_per_group[globalCh] = pc->maxSfbPerGroup;
    for (i = 0; i <= pc->sfbCnt && i < T3_OBS_SFB_MAX; i++)
        st->sfb_off[globalCh][i] = pc->sfbOffsets[i];

    /* Keep the full quantized array for the reader's covered-range check,
     * but aggregate richness only over the SFB ranges actually encoded
     * this frame (the backing buffer's tail may hold previous frames). */
    for (i = 0; i < FRAME_LEN_LONG; i++)
        st->quant[globalCh][i] = (int16_t)qc->quantSpec[i];
    {
        int si;
        for (si = 0; si < qc->sectionData.noOfSections; si++) {
            int sfb0 = qc->sectionData.sectionInfo[si].sfbStart;
            int cnt = qc->sectionData.sectionInfo[si].sfbCnt;
            int line0 = pc->sfbOffsets[sfb0];
            int line1 = pc->sfbOffsets[sfb0 + cnt];
            int line;
            for (line = line0; line < line1 && line < FRAME_LEN_LONG; line++) {
                int v = qc->quantSpec[line];
                int av = v < 0 ? -v : v;
                if (v != 0) nz++;
                asum += av;
            }
        }
    }
    st->quant_nonzero[globalCh] = nz;
    st->quant_abssum[globalCh] = asum;
}

/* -----------------------------------------------------------------------
 * lifecycle
 * --------------------------------------------------------------------- */

Word16 Task3Open(AAC_ENCODER *hAacEnc, const AACENC_CONFIG *config)
{
    Task3Enc *t;
    Word16 ch;
    int i;
    Word32 meanPe;

    if (hAacEnc == 0 || config == 0)
        return 1;

    /* Re-configuring a handle that already owns a task3 context. */
    if (hAacEnc->task3 != 0)
        Task3Close(hAacEnc, hAacEnc->voMemop);

    t = (Task3Enc *)mem_malloc(hAacEnc->voMemop, sizeof(Task3Enc), 32,
                               VO_INDEX_ENC_AAC);
    if (t == 0)
        return 1;

    memset(t, 0, sizeof(*t));
    hAacEnc->task3 = t;
    t->enc = hAacEnc;
    t->sampleRate = config->sampleRate;
    t->bitRate = config->bitRate;
    t->bandwidth = config->bandWidth;

    t->sampIndex = 3;
    for (i = 0; i < NUM_SAMPLE_RATES; i++) {
        if (sampRateTab[i] == config->sampleRate) {
            t->sampIndex = (Word16)i;
            break;
        }
    }

    /* Exact reservoir cap from the task specification:
     *   8 * floor((6144*3 - floor(bitRate*1024/sampleRate)) / 8) */
    t->avgFloorBits = (int32_t)(((int64_t)config->bitRate * FRAME_LEN_LONG /
                                 config->sampleRate));
    t->resCap = (int32_t)(8 * ((6144 * TASK3_CHANNELS - t->avgFloorBits) / 8));
    t->resBits = t->resCap;       /* initial reservoir is the cap */
    t->phase = 0;                 /* 64-bit byte-compensation phase */
    t->frameIndex = 0;

    /* Psychoacoustic configurations (same tables/rules as the legacy path,
     * parameterised by the per-channel average rate the SetParam bandwidth
     * selection already used). */
    if (InitPsyConfigurationLong(config->bitRate / TASK3_CHANNELS,
                                config->sampleRate, config->bandWidth,
                                &t->confLong) != 0)
        goto fail;
    if (InitPsyConfigurationShort(config->bitRate / TASK3_CHANNELS,
                                  config->sampleRate, config->bandWidth,
                                  &t->confShort) != 0)
        goto fail;
    if (InitTnsConfigurationLong(config->bitRate, config->sampleRate, 2,
                                 &t->confLong.tnsConf, &t->confLong, 1) != 0)
        goto fail;
    if (InitTnsConfigurationShort(config->bitRate, config->sampleRate, 2,
                                  &t->confShort.tnsConf, &t->confShort, 1) != 0)
        goto fail;

    for (ch = 0; ch < TASK3_CHANNELS; ch++) {
        t->psyData[ch].mdctDelayBuffer =
            t->delayBuf + (size_t)ch * BLOCK_SWITCHING_OFFSET;
        t->psyData[ch].mdctSpectrum =
            t->mdctSpecBuf + (size_t)ch * FRAME_LEN_LONG;

        /* C follows the mono element convention; L/R the stereo pair.  At
         * the supported 96..288 kbit/s range both select the same high
         * attack ratio constant, but the controls stay per-channel. */
        InitBlockSwitching(&t->psyData[ch].blockSwitchingControl,
                           config->bitRate, (ch == 0) ? 1 : 2);
        InitPreEchoControl(t->psyData[ch].sfbThresholdnm1,
                           t->confLong.sfbCnt,
                           t->confLong.sfbThresholdQuiet);

        t->qcCh[ch].quantSpec = t->quantBuf + (size_t)ch * FRAME_LEN_LONG;
        t->qcCh[ch].scf = t->scfBuf + (size_t)ch * MAX_GROUPED_SFB;
        t->qcCh[ch].maxValueInSfb =
            t->maxBuf + (size_t)ch * MAX_GROUPED_SFB;
    }

    /* Per-element threshold / PE adaptation history. */
    meanPe = (Word32)(10 * FRAME_LEN_LONG * config->bandWidth) /
             (config->sampleRate >> 1);
    AdjThrInit(&t->adj[0], meanPe, (Word32)config->bitRate / TASK3_CHANNELS);
    AdjThrInit(&t->adj[1], meanPe, (Word32)config->bitRate / TASK3_CHANNELS);

    t->stats.valid = 0;
    return 0;

fail:
    Task3Close(hAacEnc, hAacEnc->voMemop);
    return 2;
}

void Task3Close(AAC_ENCODER *hAacEnc, VO_MEM_OPERATOR *pMemOP)
{
    if (hAacEnc == 0 || hAacEnc->task3 == 0)
        return;
    mem_free(pMemOP, hAacEnc->task3, VO_INDEX_ENC_AAC);
    hAacEnc->task3 = 0;
}

int Task3GetLastStats(void *hCodec, Task3FrameStats *out)
{
    AAC_ENCODER *enc = (AAC_ENCODER *)hCodec;
    if (enc == 0 || out == 0 || enc->task3 == 0)
        return 1;
    *out = enc->task3->stats;
    return 0;
}

/* -----------------------------------------------------------------------
 * psychoacoustic / MDCT stage for one element
 * --------------------------------------------------------------------- */

static void t3_run_psy(Task3Enc *t, int element, Word16 *timeSignal)
{
    ELEMENT_INFO elInfo;

    memset(&elInfo, 0, sizeof(elInfo));

    if (element == 0) {
        /* SCE tag=0 : center = interleaved input channel 0 */
        elInfo.elType = ID_SCE;
        elInfo.instanceTag = 0;
        elInfo.nChannelsInEl = 1;
        elInfo.ChannelIndex[0] = 0;

        psyMain(TASK3_CHANNELS, &elInfo, timeSignal,
                t->psyData, t->tnsData,
                &t->confLong, &t->confShort,
                t->psyOutCh, &t->psyOutEl[0],
                t->tnsScratch, t->sampleRate);
    } else {
        /* CPE tag=0 : L/R = interleaved input channels 1,2.  The psyMain
         * 2-channel path performs SyncBlockSwitching, common scaling and
         * MsStereoProcessing exactly as the legacy stereo encoder. */
        elInfo.elType = ID_CPE;
        elInfo.instanceTag = 0;
        elInfo.nChannelsInEl = 2;
        elInfo.ChannelIndex[0] = 1;
        elInfo.ChannelIndex[1] = 2;

        psyMain(TASK3_CHANNELS, &elInfo, timeSignal,
                t->psyData + 1, t->tnsData + 1,
                &t->confLong, &t->confShort,
                t->psyOutCh + 1, &t->psyOutEl[1],
                t->tnsScratch, t->sampleRate);
    }
}

/* Static bit demand, form factors and raw perceptual entropy for an
 * element.  Does not mutate the psy thresholds. */
static void t3_prepare_element(Task3Enc *t, int element)
{
    int nCh = (element == 0) ? 1 : 2;
    PSY_OUT_CHANNEL *pc = t->psyOutCh + (element == 0 ? 0 : 1);
    QC_OUT_ELEMENT *qe = &t->qEl[element];
    PE_DATA peData;

    memset(qe, 0, sizeof(*qe));
    qe->adtsUsed = 0;                 /* ADTS is excluded from the raw budget */
    qe->staticBitsUsed = countStaticBitdemand(pc, &t->psyOutEl[element],
                                             (Word16)nCh, 0);
    t->stats.static_bits[element] = qe->staticBitsUsed;

    CalcFormFactor(t->logFF[element], t->logNRL[element],
                   t->logEn[element], pc, (Word16)nCh);

    memset(&peData, 0, sizeof(peData));
    prepareSfbPe(&peData, pc, t->logEn[element], t->logNRL[element],
                 (Word16)nCh, 0);
    calcSfbPe(&peData, pc, (Word16)nCh);
    t->stats.pe[element] = peData.pe;
}

/* Threshold adaptation + scale-factor estimation once per element.
 * Must be followed by t3_gain_loop(); EstimateScaleFactors mutates the
 * spectrum/scale-factor storage, so it is never re-run on rebalance. */
static void t3_estimate_element(Task3Enc *t, int element, int dynCap)
{
    int nCh = (element == 0) ? 1 : 2;
    PSY_OUT_CHANNEL *pc = t->psyOutCh + (element == 0 ? 0 : 1);
    QC_OUT_CHANNEL *qc = t->qcCh + (element == 0 ? 0 : 1);
    QC_OUT_ELEMENT *qe = &t->qEl[element];
    ELEMENT_BITS elBits;

    memset(&elBits, 0, sizeof(elBits));
    /* AdjustThresholds derives its dynamic average as
     * elBits.averageBits - staticBitsUsed, so hand it the dyn cap plus the
     * exact static demand.  The shared reservoir is frame-global; the
     * per-element ELEMENT_BITS only carries this frame's PE share. */
    elBits.chBitrate = (Word32)t->bitRate / TASK3_CHANNELS;
    elBits.averageBits = (Word16)(dynCap + qe->staticBitsUsed);
    elBits.maxBits = (Word16)(dynCap + qe->staticBitsUsed + 512);
    elBits.bitResLevel = 0;
    elBits.maxBitResBits = elBits.maxBits;
    elBits.relativeBits = 0x4000;

    AdjustThresholds(&t->adj[element], &t->adj[element].adjThrStateElem,
                     pc, &t->psyOutEl[element], t->chDist[element],
                     t->logEn[element], t->logNRL[element], qe,
                     &elBits, (Word16)nCh, 10000);

    EstimateScaleFactors(pc, qc, t->logEn[element], t->logFF[element],
                         t->logNRL[element], (Word16)nCh);
}

/* Global-gain rate loop for all channels of one element.  Re-runnable with
 * a tighter dynCap during in-frame rebalance: it continues from the
 * current globalGain (monotonic coarsening) and recomputes the final
 * quantized spectra / section data / bit counts. */
static void t3_gain_loop(Task3Enc *t, int element, int dynCap)
{
    int nCh = (element == 0) ? 1 : 2;
    PSY_OUT_CHANNEL *pcBase = t->psyOutCh + (element == 0 ? 0 : 1);
    QC_OUT_CHANNEL *qcBase = t->qcCh + (element == 0 ? 0 : 1);
    QC_OUT_ELEMENT *qe = &t->qEl[element];
    int ch;

    qe->dynBitsUsed = 0;

    for (ch = 0; ch < nCh; ch++) {
        PSY_OUT_CHANNEL *pc = &pcBase[ch];
        QC_OUT_CHANNEL *qc = &qcBase[ch];
        int globalCh = (element == 0) ? 0 : ch + 1;
        Word32 maxChDyn = (Word32)t->chDist[element][ch] * dynCap / 1000;
        Word32 iter = 0;
        Word16 chDyn = 0;
        Flag constraintsFulfilled;

        if (maxChDyn < 1)
            maxChDyn = 1;

        do {
            constraintsFulfilled = 1;

            QuantizeSpectrum(pc->sfbCnt, pc->maxSfbPerGroup, pc->sfbPerGroup,
                             pc->sfbOffsets, pc->mdctSpectrum,
                             qc->globalGain, qc->scf, qc->quantSpec);

            if (t3_calc_max_value(pc->sfbCnt, pc->maxSfbPerGroup,
                                  pc->sfbPerGroup, pc->sfbOffsets,
                                  qc->quantSpec, qc->maxValueInSfb) > MAX_QUANT) {
                constraintsFulfilled = 0;
            }

            chDyn = dynBitCount(qc->quantSpec, qc->maxValueInSfb, qc->scf,
                                pc->windowSequence, pc->sfbCnt,
                                pc->maxSfbPerGroup, pc->sfbPerGroup,
                                pc->sfbOffsets, &qc->sectionData);

            if (chDyn >= maxChDyn)
                constraintsFulfilled = 0;

            if (!constraintsFulfilled)
                qc->globalGain = qc->globalGain + 1;

            iter++;
        } while (!constraintsFulfilled && iter < 4000);

        qe->dynBitsUsed = qe->dynBitsUsed + chDyn;

        qc->mdctScale = pc->mdctScale;
        qc->groupingMask = pc->groupingMask;
        qc->windowShape = pc->windowShape;

        t3_collect_channel_stats(t, globalCh, pc, qc, (int)iter);
    }

    t->stats.dyn_bits[element] = qe->dynBitsUsed;
    AdjThrUpdate(&t->adj[element].adjThrStateElem, qe->dynBitsUsed);
}

/* Write both elements into the scratch buffer and return the exact total
 * element bit count; per-element marks are stored in stats. */
static int t3_measure_elements(Task3Enc *t)
{
    CreateBitBuffer(&t->scratchBB, t->scratchBytes,
                    (Word16)sizeof(t->scratchBytes));

    t->stats.elem_bits[0] = (int)WriteTask3SceElement(
        &t->scratchBB, 0, &t->qcCh[0], &t->psyOutCh[0]);
    t->stats.elem_bits[1] = (int)WriteTask3CpeElement(
        &t->scratchBB, 0, &t->qcCh[1], &t->psyOutCh[1], &t->psyOutEl[1]);

    return t->stats.elem_bits[0] + t->stats.elem_bits[1];
}

/* Exact tail model for the task3 settlement.  Fill is emitted as a sequence
 * of standard fill elements with a 4-bit count <= 14 (no escape coding),
 * so each element costs exactly 7 + 8*p bits.  The tail then carries
 * ID_END (3 bits) and zero alignment to the next byte boundary. */
static void t3_tail_model(int eAll, int fillPayloadBytes,
                          int *fillBits, int *alignBits, int *rawBits)
{
    int p = fillPayloadBytes;
    int nFill = (p > 0) ? (p + 13) / 14 : 0;
    int fb = 7 * nFill + 8 * p;
    int total = eAll + fb + 3;                 /* elements + fill + ID_END */
    int al = (8 - (total & 7)) & 7;           /* byte alignment bits */
    *fillBits = fb;
    *alignBits = al;
    *rawBits = total + al;
}

/* Write the single shared tail for the access unit.  Returns the exact
 * number of tail bits written (fill + END + alignment). */
static int t3_write_tail(HANDLE_BIT_BUF bs, int fillPayloadBytes)
{
    Word16 start = GetBitsAvail(bs);
    int p = fillPayloadBytes;

    while (p > 0) {
        int chunk = p > 14 ? 14 : p;
        int i;
        WriteBits(bs, ID_FIL, 3);
        WriteBits(bs, (Word32)chunk, 4);
        for (i = 0; i < chunk; i++)
            WriteBits(bs, 0, 8);              /* zero fill payload */
        p -= chunk;
    }

    WriteBits(bs, ID_END, 3);
    WriteBits(bs, 0, (8 - (bs->cntBits & 7)) & 7);

    return (int)(GetBitsAvail(bs) - start);
}

/* -----------------------------------------------------------------------
 * frame entry point
 * --------------------------------------------------------------------- */

Word16 Task3EncodeFrame(AAC_ENCODER *aacEnc,
                        Word16 *timeSignal,
                        UWord8 *outBytes,
                        VO_U32 *numOutBytes)
{
    Task3Enc *t = aacEnc->task3;
    Task3FrameStats *st;
    int sr, B, adts;
    uint64_t phaseAdd, den;
    uint32_t avgBytes;
    int avgBits, resIn, ceiling;
    int staticSum, w0, w1, cap0, cap1;
    int eAll, fillPayload, fillBits, alignBits, rawPlanned;
    int rounds;
    int totalBits, adtsBits, rawBits, totalBytes, resOut;
    HANDLE_BIT_BUF bs;

    if (t == 0 || timeSignal == 0 || outBytes == 0 || numOutBytes == 0)
        return 1;

    st = &t->stats;
    sr = t->sampleRate;
    B = t->bitRate;
    adts = aacEnc->config.adtsUsed ? 1 : 0;

    memset(st, 0, sizeof(*st));
    st->valid = 1;
    t->frameIndex++;
    st->frame_index = t->frameIndex;
    st->adts_used = adts;
    st->avg_floor_bits = t->avgFloorBits;
    st->res_cap = t->resCap;
    st->ms_digest = t->psyOutEl[1].toolsInfo.msDigest;

    /* ---- shared 64-bit phase average budget (exact specified formula) ----
     * phase starts at 0; each complete frame adds bitRate*1024; the budget
     * in bytes is phase / (8*sampleRate); the remainder is carried forward.
     * This function is only reached for a fully buffered PCM frame. */
    phaseAdd = (uint64_t)B * (uint64_t)FRAME_LEN_LONG;
    den = 8ULL * (uint64_t)sr;
    t->phase += phaseAdd;
    avgBytes = (uint32_t)(t->phase / den);
    t->phase %= den;
    avgBits = (int)avgBytes * 8;

    resIn = t->resBits;
    ceiling = avgBits + resIn;
    ceiling = t3_clampi(ceiling, 0, TASK3_FRAME_BITS_CAP);

    st->phase_remainder = (unsigned long long)t->phase;
    st->avg_bytes = (int)avgBytes;
    st->avg_bits = avgBits;
    st->res_in = resIn;
    st->frame_ceiling = ceiling;

    /* ---- real MDCT / psychoacoustics for both elements ---- */
    t3_run_psy(t, 0, timeSignal);
    t3_run_psy(t, 1, timeSignal);

    t3_prepare_element(t, 0);
    t3_prepare_element(t, 1);
    st->ms_digest = t->psyOutEl[1].toolsInfo.msDigest;

    /* ---- PE-driven dynamic split of the shared bit pool ----
     * The phase average is the nominal per-frame budget; the shared
     * reservoir may extend a frame up to `ceiling` (avg + entering res,
     * capped at 18432).  Pool size follows this frame's REAL perceptual
     * entropy demand (PE is a close direct bit-demand proxy for this
     * encoder), with the average pool as the quiet-frame floor and the
     * ceiling pool as the hard bound.  The two element shares are then
     * weighted by their current PE - there is no permanent 1:2 split. */
    w0 = st->pe[0] + 64;
    w1 = st->pe[1] + 64;
    staticSum = st->static_bits[0] + st->static_bits[1];

    /* Shared tail: ID_END (3) + byte alignment (<=7) + rounding margin. */
    {
        const int tailReserve = 12;
        int dynAvg = avgBits - staticSum - tailReserve;
        int dynHard = ceiling - staticSum - tailReserve;
        /* PE is a direct real-bit demand proxy for this encoder; keep the
         * pool at the measured demand (no inflation) so tight budgets
         * actually force the gain loop to coarsen. */
        int demandTotal = st->pe[0] + st->pe[1];
        int poolDyn;

        if (dynAvg < 64) dynAvg = 64;
        if (dynHard < 128) dynHard = 128;

        /* Quiet frames keep the nominal average pool as a rate target so
         * the threshold adaptation has a sane grant; complex frames grow
         * the pool with real demand up to the reservoir/ceiling bound. */
        poolDyn = demandTotal;
        if (poolDyn < dynAvg)
            poolDyn = dynAvg;
        if (poolDyn > dynHard)
            poolDyn = dynHard;

        cap0 = (int)((int64_t)poolDyn * w0 / (w0 + w1));
        cap1 = poolDyn - cap0;
        if (cap0 < 32) cap0 = 32;
        if (cap1 < 32) cap1 = 32;
    }
    st->dyn_cap[0] = cap0;
    st->dyn_cap[1] = cap1;

    /* ---- threshold adaptation + real quantization ---- */
    t3_estimate_element(t, 0, cap0);
    t3_gain_loop(t, 0, cap0);
    t3_estimate_element(t, 1, cap1);
    t3_gain_loop(t, 1, cap1);

    /* ---- exact element bit measurement (scratch write) ---- */
    eAll = t3_measure_elements(t);

    /* ---- single shared fill settlement ----
     * Fill is only added when the shared reservoir is already at its cap
     * (an under-used frame's surplus could not be stored) and the frame is
     * short of the phase average byte budget; exact chunked fill elements
     * then approach avgBytes without crossing the ceiling.  In every other
     * case the post-write reservoir update absorbs the real difference,
     * so the reservoir stays a genuine smoothing buffer.  There is exactly
     * one tail settlement (fill + END + alignment) per access unit. */
    fillPayload = 0;
    t3_tail_model(eAll, 0, &fillBits, &alignBits, &rawPlanned);
    if (rawPlanned / 8 < (int)avgBytes && resIn >= t->resCap) {
        int rough = (int)avgBytes - rawPlanned / 8;
        int P;
        for (P = 0; P <= rough + 16 && P <= 4096; P++) {
            int fb, al, raw;
            t3_tail_model(eAll, P, &fb, &al, &raw);
            if (raw > ceiling)
                break;
            if (raw / 8 >= (int)avgBytes) {
                fillPayload = P;
                fillBits = fb;
                alignBits = al;
                rawPlanned = raw;
                break;
            }
        }
    }

    /* ---- in-frame reallocation / re-quantization safety loop ----
     * The cap accounting above is conservative; if the exact measured
     * frame still threatens the ceiling, tighten the hungriest element and
     * continue its global-gain loop, then re-measure.  No element is ever
     * dropped or truncated. */
    rounds = 0;
    while (rawPlanned > ceiling && rounds < 8) {
        int big = (st->elem_bits[0] >= st->elem_bits[1]) ? 0 : 1;
        int over = rawPlanned - ceiling + 16;
        int newCap = st->dyn_cap[big] - over;
        if (newCap < 64)
            newCap = 64;
        st->dyn_cap[big] = newCap;
        t3_gain_loop(t, big, newCap);

        eAll = t3_measure_elements(t);
        fillPayload = 0;
        t3_tail_model(eAll, 0, &fillBits, &alignBits, &rawPlanned);
        rounds++;
    }
    st->redist_rounds = rounds;
    st->fill_bits = fillBits;
    st->align_bits = alignBits;
    st->end_bits = 3;
    st->fill_payload_bytes = fillPayload;

    /* ---- final real write: one ADTS header (optional) + SCE + CPE + tail ---- */
    aacEnc->hBitStream = CreateBitBuffer(&aacEnc->bitStream, outBytes,
                                         (Word16)(*numOutBytes > 32767
                                                  ? 32767 : *numOutBytes));
    bs = aacEnc->hBitStream;

    adtsBits = 0;
    if (adts)
        adtsBits = (int)WriteTask3AdtsHeader(bs, t->sampIndex);

    st->elem_bits[0] = (int)WriteTask3SceElement(
        bs, 0, &t->qcCh[0], &t->psyOutCh[0]);
    st->elem_bits[1] = (int)WriteTask3CpeElement(
        bs, 0, &t->qcCh[1], &t->psyOutCh[1], &t->psyOutEl[1]);
    (void)t3_write_tail(bs, fillPayload);

    totalBits = GetBitsAvail(bs);
    totalBytes = totalBits >> 3;   /* tail alignment guarantees /8 */
    if (adts)
        Task3PatchAdtsLength(outBytes, (Word32)totalBytes);

    *numOutBytes = (VO_U32)totalBytes;

    /* ---- one shared reservoir update from the REAL raw block size ----
     * ADTS header bits are excluded; clamp to the legal [0, resCap]. */
    rawBits = totalBits - adtsBits;
    resOut = resIn + avgBits - rawBits;
    resOut = t3_clampi(resOut, 0, t->resCap);
    t->resBits = resOut;

    st->raw_bits = rawBits;
    st->total_bytes = totalBytes;
    st->res_out = resOut;

    return 0;
}
