/*
 ** Copyright 2003-2010, VisualOn, Inc.
 **
 ** Licensed under the Apache License, Version 2.0 (the "License");
 ** you may not use this file except in compliance with the License.
 ** You may obtain a copy of the License at
 **
 **     http://www.apache.org/licenses/LICENSE-2.0
 **
 ** Unless required by applicable law or agreed to in writing, software
 ** distributed under the License is distributed on an "AS IS" BASIS,
 ** WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 ** See the License for the specific language governing permissions and
 ** limitations under the License.
 */
/*******************************************************************************
	File:		surround3.c

	Content:	Fixed 3.0 layout (center SCE + L/R CPE) AAC-LC encoding.

	Both channel elements run the real MDCT, psychoacoustic and quantization
	processing. The center keeps its own window switching and threshold
	history while the L/R pair keeps the original common-window / grouping /
	M-S stereo rules. The two elements share one frame average budget, one
	byte-compensation phase and a single real bit reservoir; dynamic bits
	move to the element with the higher perceptual entropy demand.

*******************************************************************************/

#include "basic_op.h"
#include "oper_32b.h"
#include <string.h>
#include "surround3.h"
#include "psy_main.h"
#include "qc_main.h"
#include "adj_thr.h"
#include "sf_estim.h"
#include "stat_bits.h"
#include "dyn_bits.h"
#include "quantize.h"
#include "line_pe.h"
#include "channel_map.h"
#include "bitenc.h"
#include "memalign.h"

#define SURROUND_CHANNELS   3
#define SHARED_END_BITS     3      /* one ID_END for the whole access unit */
#define FRAME_CAP_BITS      18432  /* hard per-frame cap for the raw block */

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static Word16 surroundCalcMaxValueInSfb(Word16 sfbCnt,
                                        Word16 maxSfbPerGroup,
                                        Word16 sfbPerGroup,
                                        Word16 sfbOffset[MAX_GROUPED_SFB],
                                        Word16 quantSpectrum[FRAME_LEN_LONG],
                                        UWord16 maxValue[MAX_GROUPED_SFB])
{
	Word16 sfbOffs, sfb;
	Word16 maxValueAll = 0;

	for (sfbOffs = 0; sfbOffs < sfbCnt; sfbOffs += sfbPerGroup) {
		for (sfb = 0; sfb < maxSfbPerGroup; sfb++) {
			Word16 line;
			Word16 maxThisSfb = 0;
			for (line = sfbOffset[sfbOffs + sfb];
			     line < sfbOffset[sfbOffs + sfb + 1]; line++) {
				Word16 absVal = abs_s(quantSpectrum[line]);
				maxThisSfb = max(maxThisSfb, absVal);
			}
			maxValue[sfbOffs + sfb] = maxThisSfb;
			maxValueAll = max(maxValueAll, maxThisSfb);
		}
	}
	return maxValueAll;
}

/* Measure the perceptual entropy of one element without committing any
 * quantization state. */
static Word16 surroundProbePe(PSY_OUT_CHANNEL psyOutChannel[MAX_CHANNELS],
                              Word16 nChannels,
                              Word16 logSfbEnergy[MAX_CHANNELS][MAX_GROUPED_SFB],
                              Word16 sfbNRelevantLines[MAX_CHANNELS][MAX_GROUPED_SFB],
                              Word16 logSfbFormFactor[MAX_CHANNELS][MAX_GROUPED_SFB])
{
	PE_DATA peData;

	memset(&peData, 0, sizeof(peData));

	CalcFormFactor(logSfbFormFactor, sfbNRelevantLines, logSfbEnergy,
	               psyOutChannel, nChannels);
	prepareSfbPe(&peData, psyOutChannel, logSfbEnergy, sfbNRelevantLines,
	             nChannels, 0);
	calcSfbPe(&peData, psyOutChannel, nChannels);
	return peData.pe;
}

/* Quantize one channel element against an explicit granted bit budget.
 * Mirrors QCMain() but keeps each element's own threshold history and lets
 * the caller decide the (shared-budget derived) grant. */
static Word16 surroundQuantizeElement(QC_STATE *hQC,
                                      ELEMENT_BITS *elBits,
                                      ADJ_THR_STATE *adjThr,
                                      PSY_OUT_CHANNEL psyOutChannel[MAX_CHANNELS],
                                      PSY_OUT_ELEMENT *psyOutElement,
                                      QC_OUT_CHANNEL qcOutChannel[MAX_CHANNELS],
                                      QC_OUT_ELEMENT *qcOutElement,
                                      Word16 nChannels,
                                      Word16 grantBits)
{
	Word16 maxChDynBits[MAX_CHANNELS];
	Word16 chBitDistribution[MAX_CHANNELS];
	Word32 ch;

	elBits->averageBits = grantBits;
	elBits->bitResLevel = 0; /* reservoir is owned by the frame, not the element */

	qcOutElement->staticBitsUsed = countStaticBitdemand(psyOutChannel,
	                                                    psyOutElement,
	                                                    nChannels,
	                                                    0);
	qcOutElement->ancBitsUsed = 0;

	/* never hand a zero dynamic budget to the threshold adjuster (it divides
	 * by the dynamic average) */
	if (elBits->averageBits < (Word16)(qcOutElement->staticBitsUsed + 1))
		elBits->averageBits = qcOutElement->staticBitsUsed + 1;

	CalcFormFactor(hQC->logSfbFormFactor, hQC->sfbNRelevantLines,
	               hQC->logSfbEnergy, psyOutChannel, nChannels);

	AdjustThresholds(adjThr,
	                 &adjThr->adjThrStateElem,
	                 psyOutChannel,
	                 psyOutElement,
	                 chBitDistribution,
	                 hQC->logSfbEnergy,
	                 hQC->sfbNRelevantLines,
	                 qcOutElement,
	                 elBits,
	                 nChannels,
	                 hQC->maxBitFac);

	EstimateScaleFactors(psyOutChannel,
	                     qcOutChannel,
	                     hQC->logSfbEnergy,
	                     hQC->logSfbFormFactor,
	                     hQC->sfbNRelevantLines,
	                     nChannels);

	for (ch = 0; ch < nChannels; ch++) {
		Word32 maxDynBits;
		maxDynBits = elBits->averageBits + elBits->bitResLevel - 7;
		maxDynBits = maxDynBits - qcOutElement->staticBitsUsed
		             + qcOutElement->ancBitsUsed;
		maxChDynBits[ch] = extract_l(chBitDistribution[ch] * maxDynBits / 1000);
		if (maxChDynBits[ch] < 0)
			maxChDynBits[ch] = 0;
	}

	qcOutElement->dynBitsUsed = 0;
	for (ch = 0; ch < nChannels; ch++) {
		Word16 chDynBits;
		Flag constraintsFulfilled;
		do {
			constraintsFulfilled = 1;

			QuantizeSpectrum(psyOutChannel[ch].sfbCnt,
			                 psyOutChannel[ch].maxSfbPerGroup,
			                 psyOutChannel[ch].sfbPerGroup,
			                 psyOutChannel[ch].sfbOffsets,
			                 psyOutChannel[ch].mdctSpectrum,
			                 qcOutChannel[ch].globalGain,
			                 qcOutChannel[ch].scf,
			                 qcOutChannel[ch].quantSpec);

			if (surroundCalcMaxValueInSfb(psyOutChannel[ch].sfbCnt,
			                              psyOutChannel[ch].maxSfbPerGroup,
			                              psyOutChannel[ch].sfbPerGroup,
			                              psyOutChannel[ch].sfbOffsets,
			                              qcOutChannel[ch].quantSpec,
			                              qcOutChannel[ch].maxValueInSfb) > MAX_QUANT) {
				constraintsFulfilled = 0;
			}

			chDynBits = dynBitCount(qcOutChannel[ch].quantSpec,
			                        qcOutChannel[ch].maxValueInSfb,
			                        qcOutChannel[ch].scf,
			                        psyOutChannel[ch].windowSequence,
			                        psyOutChannel[ch].sfbCnt,
			                        psyOutChannel[ch].maxSfbPerGroup,
			                        psyOutChannel[ch].sfbPerGroup,
			                        psyOutChannel[ch].sfbOffsets,
			                        &qcOutChannel[ch].sectionData);

			/* strict fit: a zero-demand channel must be allowed to settle
			 * at zero bits instead of being pushed forever */
			if (chDynBits > maxChDynBits[ch])
				constraintsFulfilled = 0;

			if (!constraintsFulfilled)
				qcOutChannel[ch].globalGain = qcOutChannel[ch].globalGain + 1;
		} while (!constraintsFulfilled);

		qcOutElement->dynBitsUsed += chDynBits;
		qcOutChannel[ch].mdctScale    = psyOutChannel[ch].mdctScale;
		qcOutChannel[ch].groupingMask = psyOutChannel[ch].groupingMask;
		qcOutChannel[ch].windowShape  = psyOutChannel[ch].windowShape;
	}

	AdjThrUpdate(&adjThr->adjThrStateElem, qcOutElement->dynBitsUsed);
	qcOutElement->fillBits = 0; /* fill is settled once for the whole AU */
	return 0;
}

/* Run the real psychoacoustic pipeline for one element. The PCM is laid out
 * contiguously per channel, so the sample increment is 1; array bases are
 * offset explicitly so each physical channel keeps its own history. */
static Word16 surroundPsych(AAC_ENCODER *enc,
                            ELEMENT_INFO *localEl,
                            Word16 *timeBase,
                            PSY_DATA *psyDataBase,
                            TNS_DATA *tnsDataBase,
                            PSY_OUT_CHANNEL *psyOutBase,
                            PSY_OUT_ELEMENT *psyOutElement)
{
	return psyMain(1, /* contiguous per-channel PCM increment */
	               localEl,
	               timeBase,
	               psyDataBase,
	               tnsDataBase,
	               &enc->psyKernel.psyConfLong,
	               &enc->psyKernel.psyConfShort,
	               psyOutBase,
	               psyOutElement,
	               enc->surroundScratch,
	               enc->config.sampleRate);
}

/* ------------------------------------------------------------------ */
/* open / close                                                        */
/* ------------------------------------------------------------------ */

Word16 Surround3Open(AAC_ENCODER *hAacEnc, const AACENC_CONFIG config)
{
	Word32 meanPe;
	Word16 avgBits;
	Word16 maxBitFac;
	Word64 resMax;
	Word64 avgExact;

	hAacEnc->surroundActive = 1;

	/* physical element layout: SCE = center(channel 0), CPE = L/R (1,2) */
	hAacEnc->elInfo.elType = ID_SCE;
	hAacEnc->elInfo.instanceTag = 0;
	hAacEnc->elInfo.nChannelsInEl = 1;
	hAacEnc->elInfo.ChannelIndex[0] = 0;

	hAacEnc->elInfo2.elType = ID_CPE;
	hAacEnc->elInfo2.instanceTag = 0;
	hAacEnc->elInfo2.nChannelsInEl = 2;
	hAacEnc->elInfo2.ChannelIndex[0] = 1;
	hAacEnc->elInfo2.ChannelIndex[1] = 2;

	hAacEnc->qcOut.nElements = MAX_ELEMENTS;

	/* psychoacoustic for all three physical channels */
	if (psyMainInit(&hAacEnc->psyKernel,
	                config.sampleRate,
	                config.bitRate,
	                SURROUND_CHANNELS,
	                3,
	                hAacEnc->config.bandWidth)) {
		return 1;
	}

	avgExact = ((Word64)config.bitRate * FRAME_LEN_LONG) / config.sampleRate;
	avgBits = (Word16)avgExact;

	/* element 0: SCE (center) */
	InitElementBits(&hAacEnc->qcKernel.elementBits,
	                hAacEnc->elInfo,
	                config.bitRate,
	                avgBits,
	                SHARED_END_BITS);
	meanPe = (Word16)((10 * FRAME_LEN_LONG * hAacEnc->config.bandWidth) /
	                  (config.sampleRate >> 1));
	AdjThrInit(&hAacEnc->qcKernel.adjThr, meanPe,
	           hAacEnc->qcKernel.elementBits.chBitrate);

	/* element 1: CPE (L/R) */
	InitElementBits(&hAacEnc->qcKernel.elementBits2,
	                hAacEnc->elInfo2,
	                config.bitRate,
	                avgBits,
	                SHARED_END_BITS);
	AdjThrInit(&hAacEnc->qcKernel.adjThr2, meanPe,
	           hAacEnc->qcKernel.elementBits2.chBitrate);

	maxBitFac = (Word16)((100 * (MAXBITS_COEF - MINBITS_COEF) * SURROUND_CHANNELS) /
	                     (avgBits ? avgBits : 1));
	hAacEnc->qcKernel.maxBitFac = maxBitFac;
	hAacEnc->qcKernel.globStatBits = SHARED_END_BITS;
	hAacEnc->qcKernel.isSurround = 1;
	hAacEnc->qcKernel.bitrate = config.bitRate;
	hAacEnc->qcKernel.sampleRate = config.sampleRate;
	hAacEnc->qcKernel.budgetPhase = 0;

	/* reservoir limit: 8*floor((6144*3 - floor(bitRate*1024/sampleRate))/8) */
	resMax = ((Word64)MAXBITS_COEF * SURROUND_CHANNELS) - avgExact;
	resMax = (resMax / 8) * 8;
	hAacEnc->qcKernel.resMaxBits = (Word32)resMax;
	hAacEnc->qcKernel.frameCapBits = FRAME_CAP_BITS;
	hAacEnc->qcKernel.bitResTot = (Word16)hAacEnc->qcKernel.resMaxBits;

	return 0;
}

void Surround3Close(AAC_ENCODER *hAacEnc, VO_MEM_OPERATOR *pMemOP)
{
	if (hAacEnc->surroundPcm) {
		mem_free(pMemOP, hAacEnc->surroundPcm, VO_INDEX_ENC_AAC);
		hAacEnc->surroundPcm = NULL;
	}
	if (hAacEnc->surroundScratch) {
		mem_free(pMemOP, hAacEnc->surroundScratch, VO_INDEX_ENC_AAC);
		hAacEnc->surroundScratch = NULL;
	}
}

/* ------------------------------------------------------------------ */
/* frame encoding                                                      */
/* ------------------------------------------------------------------ */

Word16 Surround3Encode(AAC_ENCODER *enc,
                       Word16 *timeSignal,
                       UWord8 *outBytes,
                       VO_U32 *numOutBytes)
{
	QC_STATE *qc = &enc->qcKernel;
	QC_OUT *qcOut = &enc->qcOut;
	Word32 i;
	Word16 grant0, grant1;
	Word32 static0, static1, dyn0, dyn1;
	Word32 avgBits, frameCap, enteringRes;
	Word32 rawNoFill, fillBits, alignBits, rawBits;
	Word64 denom;
	Word16 globUsedBits;
	Word16 pe0, pe1;

	/* PE scratch (one set per element) */
	Word16 logEn0[MAX_CHANNELS][MAX_GROUPED_SFB];
	Word16 nrl0[MAX_CHANNELS][MAX_GROUPED_SFB];
	Word16 form0[MAX_CHANNELS][MAX_GROUPED_SFB];
	Word16 logEn1[MAX_CHANNELS][MAX_GROUPED_SFB];
	Word16 nrl1[MAX_CHANNELS][MAX_GROUPED_SFB];
	Word16 form1[MAX_CHANNELS][MAX_GROUPED_SFB];

	/* local, zero-based element descriptors over the contiguous PCM blocks */
	ELEMENT_INFO sceLocal, cpeLocal;

	/* de-interleave C,L,R into contiguous per-channel blocks */
	for (i = 0; i < FRAME_LEN_LONG; i++) {
		enc->surroundPcm[0 * FRAME_LEN_LONG + i] = timeSignal[3 * i + 0]; /* C */
		enc->surroundPcm[1 * FRAME_LEN_LONG + i] = timeSignal[3 * i + 1]; /* L */
		enc->surroundPcm[2 * FRAME_LEN_LONG + i] = timeSignal[3 * i + 2]; /* R */
	}

	sceLocal.elType = ID_SCE;
	sceLocal.instanceTag = 0;
	sceLocal.nChannelsInEl = 1;
	sceLocal.ChannelIndex[0] = 0;

	cpeLocal.elType = ID_CPE;
	cpeLocal.instanceTag = 0;
	cpeLocal.nChannelsInEl = 2;
	cpeLocal.ChannelIndex[0] = 0;
	cpeLocal.ChannelIndex[1] = 1;

	/* real psychoacoustics: center alone, L/R with their own synchronization */
	surroundPsych(enc, &sceLocal, enc->surroundPcm,
	              &enc->psyKernel.psyData[0],
	              &enc->psyKernel.tnsData[0],
	              &enc->psyOut.psyOutChannel[0],
	              &enc->psyOut.psyOutElement);

	surroundPsych(enc, &cpeLocal, enc->surroundPcm + FRAME_LEN_LONG,
	              &enc->psyKernel.psyData[1],
	              &enc->psyKernel.tnsData[1],
	              &enc->psyOut.psyOutChannel[1],
	              &enc->psyOut.psyOutElement2);

	/* ---- shared 64-bit average budget with byte compensation phase ---- */
	qc->budgetPhase += (Word64)qc->bitrate * FRAME_LEN_LONG;
	denom = (Word64)8 * qc->sampleRate;
	qc->budgetByteAvg = (Word32)(qc->budgetPhase / denom);
	qc->budgetPhase -= (Word64)qc->budgetByteAvg * denom;
	avgBits = qc->budgetByteAvg * 8;

	enteringRes = qc->bitResTot;
	frameCap = avgBits + enteringRes;
	if (frameCap > qc->frameCapBits)
		frameCap = qc->frameCapBits;

	/* ---- real perceptual-entropy demand of each element ---- */
	pe0 = surroundProbePe(&enc->psyOut.psyOutChannel[0], 1, logEn0, nrl0, form0);
	pe1 = surroundProbePe(&enc->psyOut.psyOutChannel[1], 2, logEn1, nrl1, form1);
	enc->surroundPe[0] = pe0;
	enc->surroundPe[1] = pe1;

	/* static bits decide the non-negotiable part of each grant */
	static0 = countStaticBitdemand(&enc->psyOut.psyOutChannel[0],
	                               &enc->psyOut.psyOutElement, 1, 0);
	static1 = countStaticBitdemand(&enc->psyOut.psyOutChannel[1],
	                               &enc->psyOut.psyOutElement2, 2, 0);

	/* dynamic split follows the measured PE, never a fixed 1:2 ledger */
	{
		Word32 spare = frameCap - static0 - static1 - SHARED_END_BITS;
		Word32 w0 = (Word32)pe0 + 1;
		Word32 w1 = (Word32)pe1 + 1;
		Word32 d0, d1;
		if (spare < 0)
			spare = 0;
		d0 = spare * w0 / (w0 + w1);
		d1 = spare - d0;
		grant0 = (Word16)(static0 + d0);
		grant1 = (Word16)(static1 + d1);
	}

	/* ---- real quantization of both elements against the grants ---- */
	surroundQuantizeElement(qc,
	                        &qc->elementBits,
	                        &qc->adjThr,
	                        &enc->psyOut.psyOutChannel[0],
	                        &enc->psyOut.psyOutElement,
	                        &qcOut->qcChannel[0],
	                        &qcOut->qcElement,
	                        1,
	                        grant0);

	surroundQuantizeElement(qc,
	                        &qc->elementBits2,
	                        &qc->adjThr2,
	                        &enc->psyOut.psyOutChannel[1],
	                        &enc->psyOut.psyOutElement2,
	                        &qcOut->qcChannel[1],
	                        &qcOut->qcElement2,
	                        2,
	                        grant1);

	dyn0 = qcOut->qcElement.dynBitsUsed;
	dyn1 = qcOut->qcElement2.dynBitsUsed;

	/* same-frame reallocation: if the center could not spend its grant while
	 * the pair is capped, hand the spare to the pair and re-quantize it. */
	if ((static0 + dyn0) + 16 < grant0 &&
	    (static1 + dyn1) + 8 >= grant1 &&
	    grant1 < (Word16)frameCap) {
		Word16 spare = grant0 - (Word16)(static0 + dyn0);
		Word16 newGrant1 = (Word16)(grant1 + spare);
		if (newGrant1 > (Word16)frameCap)
			newGrant1 = (Word16)frameCap;
		if (newGrant1 > grant1) {
			surroundQuantizeElement(qc,
			                        &qc->elementBits2,
			                        &qc->adjThr2,
			                        &enc->psyOut.psyOutChannel[1],
			                        &enc->psyOut.psyOutElement2,
			                        &qcOut->qcChannel[1],
			                        &qcOut->qcElement2,
			                        2,
			                        newGrant1);
			grant1 = newGrant1;
			dyn1 = qcOut->qcElement2.dynBitsUsed;
		}
	}

	/* ---- single shared fill / END / byte-alignment settlement ---- */
	rawNoFill = SHARED_END_BITS + static0 + static1 + dyn0 + dyn1;

	/* fill only what the single reservoir cannot absorb */
	{
		Word32 bitResSpace = qc->resMaxBits - enteringRes;
		Word32 delta = (avgBits > rawNoFill) ? (avgBits - rawNoFill) : 0;
		fillBits = (delta > bitResSpace) ? (delta - bitResSpace) : 0;
	}
	if (fillBits) {
		/* minimum fill element is 7 bits, sizes are 7 + n*8 */
		if (fillBits < 7)
			fillBits = 7;
		fillBits = 7 + ((fillBits - 7 + 7) & ~7u);
	}
	alignBits = 7 - ((rawNoFill + fillBits - 1) & 7);
	rawBits = rawNoFill + fillBits + alignBits;

	qcOut->totStaticBitsUsed = SHARED_END_BITS + static0 + static1;
	qcOut->totDynBitsUsed = dyn0 + dyn1;
	qcOut->totAncBitsUsed = 0;
	qcOut->totFillBits = fillBits;
	qcOut->alignBits = alignBits;
	qcOut->qcElement.fillBits = fillBits;
	qcOut->qcElement2.fillBits = 0;
	qcOut->averageBitsTot = avgBits;
	qcOut->bitResTot = enteringRes;

	/* ---- write the access unit (one END/fill/alignment only) ---- */
	enc->hBitStream = CreateBitBuffer(&enc->bitStream, outBytes,
	                                  (Word16)(*numOutBytes));
	globUsedBits = rawBits;
	if (WriteBitstreamSurround(enc->hBitStream,
	                           enc->elInfo,
	                           enc->elInfo2,
	                           qcOut,
	                           &enc->psyOut,
	                           &globUsedBits,
	                           enc->psyKernel.sampleRateIdx,
	                           enc->config.adtsUsed)) {
		return 1;
	}

	/* output length follows the real number of written bits */
	*numOutBytes = GetBitsAvail(enc->hBitStream) >> 3;

	/* ---- update the single shared reservoir (ADTS header excluded) ---- */
	{
		Word32 newRes = enteringRes + avgBits - rawBits;
		if ((Word32)(enteringRes + avgBits) < rawBits)
			newRes = 0;
		if (newRes > qc->resMaxBits)
			newRes = qc->resMaxBits;
		qc->bitResTot = newRes;
		qcOut->bitResTot = newRes;
	}

	return 0;
}

Word16 Surround3GetLedger(const AAC_ENCODER *enc, SURROUND3_LEDGER *ledger)
{
	const QC_STATE *qc = &enc->qcKernel;
	if (!enc->surroundActive)
		return 1;
	ledger->phase = qc->budgetPhase;
	ledger->averageBytes = qc->budgetByteAvg;
	ledger->averageBits = qc->budgetByteAvg * 8;
	ledger->reservoirBits = qc->bitResTot;
	ledger->reservoirMax = qc->resMaxBits;
	ledger->frameCapBits = qc->frameCapBits;
	return 0;
}
