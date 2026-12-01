/*
 * Copyright (c) 2011-2019 Belledonne Communications SARL.
 *
 * This file is part of bcg729.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
#include <string.h>

#include "typedef.h"
#include "codecParameters.h"
#include "basicOperationsMacros.h"
#include "g729FixedPointMath.h"
#include "codebooks.h"
#include "utils.h"

#include "lsfSearch.h"

/*****************************************************************************/
/* Public API                                                                */
/*****************************************************************************/

int bcg729EncoderSetLSFSearch(bcg729EncoderChannelContextStruct *encoderChannelContext, int mode)
{
	if (encoderChannelContext == NULL) return -1;
	if (mode != 0 && mode != 1) return -1; /* invalid mode: leave the previous state untouched */
	encoderChannelContext->lsfSearchMode = (uint8_t)mode;
	/* every successful set restarts the statistics lifecycle: the next voice
	 * frame works in the new mode, previous statistics are invalidated */
	encoderChannelContext->lsfSearchStatsValid = 0;
	memset(encoderChannelContext->lsfSearchParameters, 0, sizeof(encoderChannelContext->lsfSearchParameters));
	encoderChannelContext->lsfSearchCost = 0;
	encoderChannelContext->lsfSearchLeafEvaluations = 0;
	encoderChannelContext->lsfSearchPrunedCandidates = 0;
	encoderChannelContext->lsfSearchBoundNodes = 0;
	return 0;
}

int bcg729EncoderGetLSFSearchStats(const bcg729EncoderChannelContextStruct *encoderChannelContext, bcg729LSFSearchStats *stats)
{
	if (encoderChannelContext == NULL || stats == NULL) return -1; /* do not write stats on failure */
	stats->valid = encoderChannelContext->lsfSearchStatsValid;
	memcpy(stats->parameters, encoderChannelContext->lsfSearchParameters, sizeof(stats->parameters));
	stats->cost = encoderChannelContext->lsfSearchCost;
	stats->leaf_evaluations = encoderChannelContext->lsfSearchLeafEvaluations;
	stats->pruned_candidates = encoderChannelContext->lsfSearchPrunedCandidates;
	stats->bound_nodes = encoderChannelContext->lsfSearchBoundNodes;
	return 0;
}

/*****************************************************************************/
/* Candidate reconstruction                                                  */
/*****************************************************************************/

/*****************************************************************************/
/* stabilizeLSFVector : rebuild one candidate from its pre-rearrangement     */
/*      vector v (L1+L2/L3 sums in Q2.13) exactly as the decoder computeqLSF */
/*      does: two GAP rearrangements, MA prediction with fixed point         */
/*      rounding, insertion sort, low limit on coefficient 0, minimum        */
/*      distance repair and upper limit.                                     */
/*    parameters:                                                            */
/*      -(i) v : 10 pre-rearrangement coefficients in Q2.13                  */
/*      -(i) L0 : MA predictor switch                                        */
/*      -(i) previousqLSF : entering 4 rows MA prediction history in Q2.13   */
/*      -(o) residual : rearranged quantizer output in Q2.13 (the vector     */
/*           entering the MA history when this candidate wins)               */
/*      -(o) stableLSF : final stabilized qLSF in Q2.13                      */
/*****************************************************************************/
static void stabilizeLSFVector(const word16_t v[NB_LSP_COEFF], uint16_t L0,
	const word16_t previousqLSF[MA_MAX_K][NB_LSP_COEFF],
	word16_t residual[NB_LSP_COEFF], word16_t stableLSF[NB_LSP_COEFF])
{
	int i, j;

	/* rearrange in order to have a minimum distance between two consecutive coefficients, spec 3.2.4 */
	memcpy(residual, v, NB_LSP_COEFF*sizeof(word16_t));
	rearrangeCoefficients(residual, GAP1);
	rearrangeCoefficients(residual, GAP2); /* residual still in Q2.13 */

	/* compute qLSF spec 3.2.4 eq20 from the entering history */
	for (i=0; i<NB_LSP_COEFF; i++) {
		word32_t acc = MULT16_16(MAPredictorSum[L0][i], residual[i]); /* (1 - Sum Pi,k)*l^(i)(m) Q15 * Q13 -> Q28 */
		for (j=0; j<MA_MAX_K; j++) {
			acc = MAC16_16(acc, MAPredictor[L0][j][i], previousqLSF[j][i]);
		}
		/* acc in Q2.28, shift back to Q2.13 with rounding */
		stableLSF[i] = (word16_t)PSHR(acc, 15);
	}

	/* qLSF stability, in the decoder computeqLSF order */
	insertionSort(stableLSF, NB_LSP_COEFF);

	/* check for low limit on coefficient 0 (the decoder checks index 0) */
	if (stableLSF[0]<qLSF_MIN) {
		stableLSF[0] = qLSF_MIN;
	}

	/* check and rectify minimum distance between two consecutive qLSF */
	for (i=0; i<NB_LSP_COEFF-1; i++) {
		if (SUB16(stableLSF[i+1],stableLSF[i])<MIN_qLSF_DISTANCE) {
			stableLSF[i+1] = ADD16(stableLSF[i],MIN_qLSF_DISTANCE);
		}
	}

	/* check for upper limit on last coefficient */
	if (stableLSF[NB_LSP_COEFF-1]>qLSF_MAX) {
		stableLSF[NB_LSP_COEFF-1] = qLSF_MAX;
	}
}

/*****************************************************************************/
/* reconstructCandidate : full stabilization chain for one (L0,L1,L2,L3)     */
/*      tuple: rebuild L1+L2/L3 from the codebooks, then stabilize.          */
/*****************************************************************************/
static void reconstructCandidate(const uint16_t tuple[4], const word16_t previousqLSF[MA_MAX_K][NB_LSP_COEFF],
	word16_t residual[NB_LSP_COEFF], word16_t stableLSF[NB_LSP_COEFF])
{
	int i;
	word16_t v[NB_LSP_COEFF];
	/* reconstruct vector from the codebooks spec 3.2.4 eq19 */
	for (i=0; i<NB_LSP_COEFF/2; i++) {
		v[i] = ADD16(L1[tuple[1]][i], L2L3[tuple[2]][i]);
	}
	for (i=NB_LSP_COEFF/2; i<NB_LSP_COEFF; i++) {
		v[i] = ADD16(L1[tuple[1]][i], L2L3[tuple[3]][i]);
	}
	stabilizeLSFVector(v, tuple[0], previousqLSF, residual, stableLSF);
}

/*****************************************************************************/
/* stabilizedCost : exact objective of the exact search mode:                */
/*      sum(weights[i]*(stableLSF[i]-LSF[i])^2) accumulated in uint64,       */
/*      the Q11 weight fractional bits are neither truncated nor divided out */
/*****************************************************************************/
static uint64_t stabilizedCost(const word16_t stableLSF[NB_LSP_COEFF], const word16_t LSF[NB_LSP_COEFF],
	const uword16_t weights[NB_LSP_COEFF])
{
	int i;
	uint64_t cost = 0;
	for (i=0; i<NB_LSP_COEFF; i++) {
		int32_t diff = SUB32(stableLSF[i], LSF[i]);
		cost += (uint64_t)weights[i]*(uint64_t)((int64_t)diff*(int64_t)diff);
	}
	return cost;
}

/*****************************************************************************/
/* Subset lower bounds                                                       */
/*                                                                           */
/* A node of the search tree is a subset of tuples sharing a prefix:         */
/* (L0,L1) nodes hold 32x32=1024 tuples, (L0,L1,L2) nodes hold 32 tuples.    */
/* For every candidate of a node, the pre-rearrangement vector               */
/*      v[i] = L1[l1][i] + L2L3[l2][i] (i<5), L1[l1][i] + L2L3[l3][i] (i>=5) */
/* is componentwise bounded by the corners                                   */
/*      loV[i] = L1[l1][i] + min over the node of L2L3[.][i],                */
/*      hiV[i] = L1[l1][i] + max over the node of L2L3[.][i].                */
/* Every stage of the stabilization chain is componentwise monotone          */
/* non-decreasing in v:                                                      */
/*   - one GAP rearrangement step maps (x,y) to                              */
/*     (x-g, y+g) with g = max(0, trunc((x-y+J)/2)); both outputs are        */
/*     non-decreasing in x and in y (increasing an input by 1 changes g by   */
/*     at most 1 and the corresponding output by at least 0), so both GAP    */
/*     passes keep monotonicity, including across the L2/L3 split;           */
/*   - the MA prediction multiplies residual[i] by MAPredictorSum[L0][i],    */
/*     which is positive for every i and both L0 in this codebook, and adds  */
/*     a history term constant over the node; the rounding PSHR(.,15) is a   */
/*     floor after adding 1<<14, non-decreasing, so signed rounding is       */
/*     covered;                                                              */
/*   - the i-th order statistic computed by the insertion sort is            */
/*     non-decreasing in every input;                                        */
/*   - the repairs max(s[0],qLSF_MIN), s[i+1] = max(s[i+1], s[i]+            */
/*     MIN_qLSF_DISTANCE) and min(s[9],qLSF_MAX) are non-decreasing maps.    */
/* Hence for every candidate of the node,                                    */
/*      stabilize(loV)[i] <= stableLSF[i] <= stabilize(hiV)[i],              */
/* and with w[i] >= 0,                                                       */
/*      cost >= sum_i w[i] * dist(LSF[i], [loStable[i], hiStable[i]])^2      */
/* is a conservative lower bound of every candidate cost in the node.        */
/* Candidates are visited in lexicographic order and the best cost only      */
/* decreases, so a node whose bound is greater than or equal to the current  */
/* best cost cannot contain the final winner: equal-cost tuples inside are   */
/* lexicographically larger than the current best and lose the tie break.    */
/*****************************************************************************/
static uint64_t subsetLowerBound(const word16_t loV[NB_LSP_COEFF], const word16_t hiV[NB_LSP_COEFF], uint16_t L0,
	const word16_t previousqLSF[MA_MAX_K][NB_LSP_COEFF],
	const word16_t LSF[NB_LSP_COEFF], const uword16_t weights[NB_LSP_COEFF])
{
	int i;
	word16_t loStable[NB_LSP_COEFF], hiStable[NB_LSP_COEFF], scratch[NB_LSP_COEFF];
	uint64_t bound = 0;

	stabilizeLSFVector(loV, L0, previousqLSF, scratch, loStable);
	stabilizeLSFVector(hiV, L0, previousqLSF, scratch, hiStable);

	for (i=0; i<NB_LSP_COEFF; i++) {
		int32_t distance = 0;
		if (LSF[i]<loStable[i]) {
			distance = SUB32(loStable[i], LSF[i]);
		} else if (LSF[i]>hiStable[i]) {
			distance = SUB32(LSF[i], hiStable[i]);
		}
		bound += (uint64_t)weights[i]*(uint64_t)((int64_t)distance*(int64_t)distance);
	}
	return bound;
}

/*****************************************************************************/
/* exactLSFSearch : see lsfSearch.h                                          */
/*      Branch and bound over (L0,L1) and (L0,L1,L2) prefix nodes. The worst */
/*      case degenerates to the full enumeration of the 262144 tuples, the   */
/*      result is always the exact minimum with lexicographic tie breaking.  */
/*****************************************************************************/
void exactLSFSearch(const word16_t LSF[NB_LSP_COEFF], const uword16_t weights[NB_LSP_COEFF],
	const word16_t previousqLSF[MA_MAX_K][NB_LSP_COEFF],
	uint16_t parameters[4], word16_t winnerResidual[NB_LSP_COEFF], word16_t winnerStableLSF[NB_LSP_COEFF],
	bcg729LSFSearchStats *stats)
{
	int i;
	uint16_t L0, l1, l2, l3;
	word16_t minL2L3[NB_LSP_COEFF], maxL2L3[NB_LSP_COEFF]; /* per coefficient range of the L2L3 codebook */
	uint64_t bestCost = UINT64_MAX;
	uint64_t leafEvaluations = 0, prunedCandidates = 0, boundNodes = 0;
	word16_t residual[NB_LSP_COEFF], stableLSF[NB_LSP_COEFF];

	/* per coefficient min/max of the second stage codebook, used to build the
	 * componentwise corners of the pre-rearrangement vector for each node */
	for (i=0; i<NB_LSP_COEFF; i++) {
		word16_t currentMin = L2L3[0][i], currentMax = L2L3[0][i];
		int k;
		for (k=1; k<L2_RANGE; k++) {
			if (L2L3[k][i]<currentMin) currentMin = L2L3[k][i];
			if (L2L3[k][i]>currentMax) currentMax = L2L3[k][i];
		}
		minL2L3[i] = currentMin;
		maxL2L3[i] = currentMax;
	}

#ifdef BCG729_LSF_SEARCH_OBSERVERS
	bcg729TestLSFSearchFrame(LSF, weights, previousqLSF);
#endif

	for (L0=0; L0<L0_RANGE; L0++) {
		for (l1=0; l1<L1_RANGE; l1++) {
			word16_t loV[NB_LSP_COEFF], hiV[NB_LSP_COEFF];
			uint64_t bound;
			int pruned;

			/* node (L0,l1): all (l2,l3) tuples, 1024 candidates */
			for (i=0; i<NB_LSP_COEFF; i++) {
				loV[i] = ADD16(L1[l1][i], minL2L3[i]);
				hiV[i] = ADD16(L1[l1][i], maxL2L3[i]);
			}
			bound = subsetLowerBound(loV, hiV, L0, previousqLSF, LSF, weights);
			boundNodes++;
			pruned = (bound>=bestCost);
			if (pruned) {
				prunedCandidates += (uint64_t)L2_RANGE*L3_RANGE;
			}
#ifdef BCG729_LSF_SEARCH_OBSERVERS
			{
				uint16_t minTuple[4], maxTuple[4];
				minTuple[0] = L0; minTuple[1] = l1; minTuple[2] = 0; minTuple[3] = 0;
				maxTuple[0] = L0; maxTuple[1] = l1; maxTuple[2] = L2_RANGE-1; maxTuple[3] = L3_RANGE-1;
				bcg729TestLSFSearchBound(minTuple, maxTuple, bound, bestCost, pruned);
			}
#endif
			if (pruned) continue;

			for (l2=0; l2<L2_RANGE; l2++) {
				/* node (L0,l1,l2): all l3 tuples, 32 candidates */
				for (i=0; i<NB_LSP_COEFF/2; i++) {
					loV[i] = ADD16(L1[l1][i], L2L3[l2][i]);
					hiV[i] = loV[i];
				}
				for (i=NB_LSP_COEFF/2; i<NB_LSP_COEFF; i++) {
					loV[i] = ADD16(L1[l1][i], minL2L3[i]);
					hiV[i] = ADD16(L1[l1][i], maxL2L3[i]);
				}
				bound = subsetLowerBound(loV, hiV, L0, previousqLSF, LSF, weights);
				boundNodes++;
				pruned = (bound>=bestCost);
				if (pruned) {
					prunedCandidates += L3_RANGE;
				}
#ifdef BCG729_LSF_SEARCH_OBSERVERS
				{
					uint16_t minTuple[4], maxTuple[4];
					minTuple[0] = L0; minTuple[1] = l1; minTuple[2] = l2; minTuple[3] = 0;
					maxTuple[0] = L0; maxTuple[1] = l1; maxTuple[2] = l2; maxTuple[3] = L3_RANGE-1;
					bcg729TestLSFSearchBound(minTuple, maxTuple, bound, bestCost, pruned);
				}
#endif
				if (pruned) continue;

				for (l3=0; l3<L3_RANGE; l3++) {
					uint16_t tuple[4];
					uint64_t cost;
					tuple[0] = L0; tuple[1] = l1; tuple[2] = l2; tuple[3] = l3;
					reconstructCandidate(tuple, previousqLSF, residual, stableLSF);
					cost = stabilizedCost(stableLSF, LSF, weights);
					leafEvaluations++;
#ifdef BCG729_LSF_SEARCH_OBSERVERS
					bcg729TestLSFSearchLeaf(tuple, cost);
#endif
					/* strict improvement: equal costs keep the lexicographically
					 * smaller tuple, visited earlier */
					if (cost<bestCost) {
						bestCost = cost;
						memcpy(parameters, tuple, 4*sizeof(uint16_t));
						memcpy(winnerResidual, residual, NB_LSP_COEFF*sizeof(word16_t));
						memcpy(winnerStableLSF, stableLSF, NB_LSP_COEFF*sizeof(word16_t));
					}
				}
			}
		}
	}

	stats->valid = 1;
	memcpy(stats->parameters, parameters, 4*sizeof(uint16_t));
	stats->cost = bestCost;
	stats->leaf_evaluations = leafEvaluations;
	stats->pruned_candidates = prunedCandidates;
	stats->bound_nodes = boundNodes;
}
