/*
 * Tests for the exact LSF search mode (bcg729EncoderSetLSFSearch).
 *
 * This file registers its cases through task_support/check.h (no main here,
 * the driver provides it). Every expected value is produced by an
 * independent natural-integer reference written below: it reads the
 * codebook tables and uses the sanctioned upstream analysis acos
 * approximation, but never calls the production search, the production
 * candidate reconstruction or the production arithmetic macros.
 *
 * The production search is compiled into this translation unit with
 * BCG729_LSF_SEARCH_OBSERVERS so the bounds cases can inspect the subset
 * nodes the search actually processed; the normal library build never
 * exports these observation points.
 */
#include <stdint.h>
#include <string.h>

#include "task_support/check.h"
#include "task_support/input.h"
#include "task_support/first_frame.h"

#include "typedef.h"
#include "codecParameters.h"
#include "codebooks.h"
#include "g729FixedPointMath.h"
#include "bcg729/encoder.h"
#include "bcg729/decoder.h"
#include "bcg729/lsfSearch.h"

#define BCG729_LSF_SEARCH_OBSERVERS 1
#include "src/lsfSearch.c"

#define NB_COEFF NB_LSP_COEFF
#define TOTAL_TUPLES ((uint64_t)L0_RANGE*L1_RANGE*L2_RANGE*L3_RANGE)

/******************************************************************/
/* test-side independent natural-integer reference                */
/******************************************************************/

/* signed floor division by 2^n, avoids implementation defined >> on negatives */
static int64_t ref_floor_pow2(int64_t x, unsigned n)
{
	int64_t d = (int64_t)1<<n;
	return (x>=0) ? x/d : -(((-x)+d-1)/d);
}

/* LSF (Q13) and weights (Q11) from the analysis LSP, following the
 * LSPQuantization rules: upstream fixed point acos, squared threshold
 * truncated in Q13, times 10, plus 2, divided by 4 with rounding, saturated,
 * and the 1.2 boost of coefficients 4 and 5 */
static void ref_analysis(const int16_t lsp[NB_COEFF], int16_t lsf[NB_COEFF], uint16_t weights[NB_COEFF])
{
	int32_t threshold[NB_COEFF];
	int i;
	for (i=0; i<NB_COEFF; i++) lsf[i] = g729Acos_Q15Q13(lsp[i]);
	threshold[0] = (int32_t)lsf[1]-9221; /* 0.04*Pi+1 in Q13 */
	for (i=1; i<NB_COEFF-1; i++) threshold[i] = (int32_t)lsf[i+1]-lsf[i-1]-8192; /* 1 in Q13 */
	threshold[NB_COEFF-1] = 15485-(int32_t)lsf[NB_COEFF-2]; /* 0.92*Pi-1 in Q13 */
	for (i=0; i<NB_COEFF; i++) {
		int64_t v = 2048; /* 1 in Q11 */
		if (threshold[i]<=0) v += ref_floor_pow2(ref_floor_pow2((int64_t)threshold[i]*threshold[i],13)*10+2,2);
		if (v>32767) v = 32767;
		weights[i] = (uint16_t)v;
	}
	weights[4] = (uint16_t)ref_floor_pow2((int64_t)weights[4]*19661,14); /* 1.2 in Q14 */
	weights[5] = (uint16_t)ref_floor_pow2((int64_t)weights[5]*19661,14);
}

/* stabilization chain in plain integers: two sequential GAP passes, MA
 * prediction with signed floor rounding, sort, low limit on coefficient 0,
 * minimum distance repair, upper limit. residual/stable/presort may be NULL */
static void ref_stabilize(const int32_t v[NB_COEFF], uint16_t L0, const int16_t history[4][NB_COEFF],
	int16_t residual[NB_COEFF], int16_t stable[NB_COEFF], int16_t presort[NB_COEFF])
{
	int32_t r[NB_COEFF], q[NB_COEFF];
	int i, j, pass;
	for (i=0; i<NB_COEFF; i++) r[i] = v[i];
	for (pass=0; pass<2; pass++) {
		int32_t gap = pass?5:10; /* GAP2 then GAP1 values as in the spec */
		for (i=1; i<NB_COEFF; i++) {
			int32_t d = (r[i-1]-r[i]+gap)/2; /* truncating C division, in-range values */
			if (d>0) { r[i-1] -= d; r[i] += d; }
		}
	}
	for (i=0; i<NB_COEFF; i++) {
		int64_t acc = (int64_t)MAPredictorSum[L0][i]*r[i];
		if (residual) residual[i] = (int16_t)r[i];
		for (j=0; j<4; j++) acc += (int64_t)MAPredictor[L0][j][i]*history[j][i];
		q[i] = (int16_t)ref_floor_pow2(acc+16384,15); /* Q28 -> Q13 with rounding */
	}
	if (presort) for (i=0; i<NB_COEFF; i++) presort[i] = (int16_t)q[i];
	/* insertion sort */
	for (i=1; i<NB_COEFF; i++) {
		int32_t value = q[i];
		for (j=i; j>0 && q[j-1]>value; j--) q[j] = q[j-1];
		q[j] = value;
	}
	if (q[0]<40) q[0] = 40; /* low limit on coefficient 0, decoder order */
	for (i=0; i<NB_COEFF-1; i++) if (q[i+1]-q[i]<321) q[i+1] = q[i]+321;
	if (q[NB_COEFF-1]>25681) q[NB_COEFF-1] = 25681;
	if (stable) for (i=0; i<NB_COEFF; i++) stable[i] = (int16_t)q[i];
}

/* exact cost of one tuple: sum(weights[i]*(stable[i]-LSF[i])^2) in uint64 */
static uint64_t ref_cost(const uint16_t tuple[4], const int16_t history[4][NB_COEFF],
	const int16_t lsf[NB_COEFF], const uint16_t weights[NB_COEFF],
	int16_t residual[NB_COEFF], int16_t stable[NB_COEFF])
{
	int32_t v[NB_COEFF];
	int16_t stableLocal[NB_COEFF];
	int16_t *finalStable = stable?stable:stableLocal;
	uint64_t cost = 0;
	int i;
	for (i=0; i<NB_COEFF; i++) v[i] = (int32_t)L1[tuple[1]][i]+L2L3[tuple[i<5?2:3]][i];
	ref_stabilize(v, tuple[0], history, residual, finalStable, NULL);
	for (i=0; i<NB_COEFF; i++) {
		int64_t diff = (int64_t)finalStable[i]-lsf[i];
		cost += (uint64_t)weights[i]*(uint64_t)(diff*diff);
	}
	return cost;
}

/* full exhaustive reference over the 262144 tuples, lexicographic tie break */
static void ref_exhaustive(const int16_t lsf[NB_COEFF], const uint16_t weights[NB_COEFF],
	const int16_t history[4][NB_COEFF], uint16_t bestTuple[4], uint64_t *bestCost)
{
	uint16_t tuple[4];
	uint64_t best = UINT64_MAX;
	for (tuple[0]=0; tuple[0]<L0_RANGE; tuple[0]++)
		for (tuple[1]=0; tuple[1]<L1_RANGE; tuple[1]++)
			for (tuple[2]=0; tuple[2]<L2_RANGE; tuple[2]++)
				for (tuple[3]=0; tuple[3]<L3_RANGE; tuple[3]++) {
					uint64_t cost = ref_cost(tuple, history, lsf, weights, NULL, NULL);
					if (cost<best) { /* strict: keeps the lexicographically smallest minimizer */
						best = cost;
						memcpy(bestTuple, tuple, sizeof(tuple));
					}
				}
	*bestCost = best;
}

/* minimum cost over a rectangular tuple range, with the lexicographically
 * smallest minimizer; used to audit the production subset bounds */
static uint64_t ref_range_minimum(const uint16_t loTuple[4], const uint16_t hiTuple[4],
	const int16_t lsf[NB_COEFF], const uint16_t weights[NB_COEFF], const int16_t history[4][NB_COEFF],
	uint16_t bestTuple[4])
{
	uint16_t tuple[4];
	uint64_t best = UINT64_MAX;
	for (tuple[0]=(uint16_t)loTuple[0]; tuple[0]<=hiTuple[0]; tuple[0]++)
		for (tuple[1]=(uint16_t)loTuple[1]; tuple[1]<=hiTuple[1]; tuple[1]++)
			for (tuple[2]=(uint16_t)loTuple[2]; tuple[2]<=hiTuple[2]; tuple[2]++)
				for (tuple[3]=(uint16_t)loTuple[3]; tuple[3]<=hiTuple[3]; tuple[3]++) {
					uint64_t cost = ref_cost(tuple, history, lsf, weights, NULL, NULL);
					if (cost<best) {
						best = cost;
						if (bestTuple) memcpy(bestTuple, tuple, sizeof(tuple));
					}
				}
	return best;
}

/* parse the first 18 bits (L0,L1,L2,L3) of a voice frame bitstream */
static void parse_l_parameters(const uint8_t bitStream[10], uint16_t parameters[4])
{
	parameters[0] = bitStream[0]>>7;
	parameters[1] = bitStream[0]&0x7f;
	parameters[2] = bitStream[1]>>3;
	parameters[3] = ((bitStream[1]&0x7)<<2)|(bitStream[2]>>6);
}

static int tuple_lex_compare(const uint16_t a[4], const uint16_t b[4])
{
	int i;
	for (i=0; i<4; i++) {
		if (a[i]!=b[i]) return (a[i]<b[i])?-1:1;
	}
	return 0;
}

/* field-wise statistics comparison (padding bytes are not meaningful) */
static int stats_equal(const bcg729LSFSearchStats *a, const bcg729LSFSearchStats *b)
{
	return a->valid==b->valid
		&& !memcmp(a->parameters, b->parameters, sizeof(a->parameters))
		&& a->cost==b->cost
		&& a->leaf_evaluations==b->leaf_evaluations
		&& a->pruned_candidates==b->pruned_candidates
		&& a->bound_nodes==b->bound_nodes;
}

/******************************************************************/
/* test-only observers of the production search                   */
/******************************************************************/
#define OBS_MAX_NODES 9000
static struct {
	uint16_t lo[4], hi[4];
	uint64_t bound, best;
	int pruned;
} obsNodes[OBS_MAX_NODES];
static unsigned obsNodeCount;
static uint64_t obsLeafCount;
static int16_t obsLSF[NB_COEFF];
static uint16_t obsWeights[NB_COEFF];
static int16_t obsHistory[4][NB_COEFF];
static int obsArmed = 0;

void bcg729TestLSFSearchFrame(const word16_t LSF[NB_LSP_COEFF], const uword16_t weights[NB_LSP_COEFF],
	const word16_t previousqLSF[MA_MAX_K][NB_LSP_COEFF])
{
	if (!obsArmed) return;
	memcpy(obsLSF, LSF, sizeof(obsLSF));
	memcpy(obsWeights, weights, sizeof(obsWeights));
	memcpy(obsHistory, previousqLSF, sizeof(obsHistory));
	obsNodeCount = 0;
	obsLeafCount = 0;
}

void bcg729TestLSFSearchBound(const uint16_t minTuple[4], const uint16_t maxTuple[4],
	uint64_t lowerBound, uint64_t bestCost, int pruned)
{
	if (!obsArmed) return;
	if (obsNodeCount<OBS_MAX_NODES) {
		memcpy(obsNodes[obsNodeCount].lo, minTuple, sizeof(obsNodes[0].lo));
		memcpy(obsNodes[obsNodeCount].hi, maxTuple, sizeof(obsNodes[0].hi));
		obsNodes[obsNodeCount].bound = lowerBound;
		obsNodes[obsNodeCount].best = bestCost;
		obsNodes[obsNodeCount].pruned = pruned;
		obsNodeCount++;
	}
}

void bcg729TestLSFSearchLeaf(const uint16_t tuple[4], uint64_t cost)
{
	(void)tuple; (void)cost;
	if (!obsArmed) return;
	obsLeafCount++;
}

/******************************************************************/
/* optimality                                                     */
/******************************************************************/

/* frame 0 witness: the exact search finds the documented minimum while the
 * legacy L1-first selection provably misses the stabilized optimum */
static int case_first_frame_witness(void)
{
	static const int16_t initRow[NB_COEFF] = {2339,4679,7018,9358,11698,14037,16377,18717,21056,23396};
	bcg729EncoderChannelContextStruct *encoder = initBcg729EncoderChannel(0);
	bcg729EncoderChannelContextStruct *legacy = initBcg729EncoderChannel(0);
	bcg729LSFSearchStats stats;
	int16_t input[80], lsf[NB_COEFF], history[4][NB_COEFF], residual[NB_COEFF], stable[NB_COEFF];
	uint16_t weights[NB_COEFF], parameters[4], bestTuple[4];
	uint8_t bitStream[10], length = 0;
	uint64_t bestCost;
	int i, j;

	TASK_CHECK(encoder!=NULL && legacy!=NULL);
	TASK_CHECK(bcg729EncoderSetLSFSearch(encoder,1)==0);
	TASK_CHECK(bcg729EncoderGetLSFSearchStats(encoder,&stats)==0 && stats.valid==0);

	/* entering MA history is the documented initial row, 4 times */
	memcpy(history, encoder->previousqLSF, sizeof(history));
	for (j=0; j<4; j++) TASK_CHECK(!memcmp(history[j], initRow, sizeof(initRow)));

	task_input(0, input);
	bcg729Encoder(encoder, input, bitStream, &length);
	TASK_CHECK(length==10);
	TASK_CHECK(bcg729EncoderGetLSFSearchStats(encoder,&stats)==0 && stats.valid==1);

	/* the winner is the documented exact minimum */
	TASK_CHECK(!memcmp(stats.parameters, task_first_best, sizeof(stats.parameters)));
	TASK_CHECK(stats.cost==TASK_FIRST_COST);
	TASK_CHECK(stats.leaf_evaluations>0 && stats.leaf_evaluations+stats.pruned_candidates==TOTAL_TUPLES);
	TASK_CHECK(stats.bound_nodes>0);

	/* analysis LSF and weights derived independently match the witness */
	ref_analysis(encoder->previousLSPCoefficients, lsf, weights);
	TASK_CHECK(!memcmp(lsf, task_first_lsf, sizeof(lsf)));
	TASK_CHECK(!memcmp(weights, task_first_weights, sizeof(weights)));

	/* independent natural-integer cost of the witness tuples */
	TASK_CHECK(ref_cost(task_first_best, (const int16_t (*)[NB_COEFF])history, lsf, weights, residual, stable)==TASK_FIRST_COST);
	TASK_CHECK(ref_cost(task_first_old, (const int16_t (*)[NB_COEFF])history, lsf, weights, NULL, NULL)==TASK_FIRST_OLD_COST);

	/* the bitstream carries the winning tuple in its first 18 bits */
	parse_l_parameters(bitStream, parameters);
	TASK_CHECK(!memcmp(parameters, task_first_best, sizeof(parameters)));

	/* the winner residual enters the MA history exactly once */
	TASK_CHECK(!memcmp(encoder->previousqLSF[0], residual, sizeof(residual)));
	for (j=1; j<4; j++) TASK_CHECK(!memcmp(encoder->previousqLSF[j], history[j-1], sizeof(history[0])));

	/* slow full enumeration recomputes the same minimum from the same data */
	ref_exhaustive(lsf, weights, (const int16_t (*)[NB_COEFF])history, bestTuple, &bestCost);
	TASK_CHECK(bestCost==TASK_FIRST_COST);
	TASK_CHECK(!memcmp(bestTuple, task_first_best, sizeof(bestTuple)));

	/* concrete counterexample: the legacy L1-first selection of the very same
	 * frame lands on a tuple whose stabilized cost is strictly higher */
	task_input(0, input);
	bcg729Encoder(legacy, input, bitStream, &length);
	TASK_CHECK(length==10);
	parse_l_parameters(bitStream, parameters);
	TASK_CHECK(!memcmp(parameters, task_first_old, sizeof(parameters)));
	TASK_CHECK(TASK_FIRST_OLD_COST>TASK_FIRST_COST);
	TASK_CHECK(ref_cost(parameters, (const int16_t (*)[NB_COEFF])history, lsf, weights, NULL, NULL)>bestCost);
	for (i=0; i<4; i++) TASK_CHECK(stats.parameters[i]==task_first_best[i]);

	closeBcg729EncoderChannel(encoder);
	closeBcg729EncoderChannel(legacy);
	return 0;
}

/* the whole 16 frame stream: every frame matches the slow exhaustive
 * reference, the bitstream, the committed history and the continuous decoder */
static int case_stream_exhaustive_reference(void)
{
	bcg729EncoderChannelContextStruct *encoder = initBcg729EncoderChannel(0);
	bcg729DecoderChannelContextStruct *decoder = initBcg729DecoderChannel();
	bcg729LSFSearchStats stats;
	unsigned frame;
	int i, j, pruningSeen = 0;

	TASK_CHECK(encoder!=NULL && decoder!=NULL);
	TASK_CHECK(bcg729EncoderSetLSFSearch(encoder,1)==0);

	for (frame=0; frame<16; frame++) {
		int16_t input[80], output[80], lsf[NB_COEFF], residual[NB_COEFF], stable[NB_COEFF];
		int16_t history[4][NB_COEFF];
		uint16_t weights[NB_COEFF], parameters[4], bestTuple[4];
		uint8_t bitStream[10], length = 0;
		uint64_t bestCost;

		memcpy(history, encoder->previousqLSF, sizeof(history)); /* entering history */
		task_input(frame, input);
		bcg729Encoder(encoder, input, bitStream, &length);
		TASK_CHECK(length==10);
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(encoder,&stats)==0 && stats.valid==1);

		/* independent analysis and slow exhaustive reference for this frame */
		ref_analysis(encoder->previousLSPCoefficients, lsf, weights);
		ref_exhaustive(lsf, weights, (const int16_t (*)[NB_COEFF])history, bestTuple, &bestCost);
		TASK_CHECK(!memcmp(stats.parameters, bestTuple, sizeof(bestTuple)));
		TASK_CHECK(stats.cost==bestCost);

		/* the bitstream first 18 bits carry the winning tuple */
		parse_l_parameters(bitStream, parameters);
		TASK_CHECK(!memcmp(parameters, stats.parameters, sizeof(parameters)));

		/* accounting: every tuple is either fully rebuilt or safely excluded */
		TASK_CHECK(stats.leaf_evaluations>0 && stats.leaf_evaluations<=TOTAL_TUPLES);
		TASK_CHECK(stats.leaf_evaluations+stats.pruned_candidates==TOTAL_TUPLES);
		TASK_CHECK(stats.pruned_candidates==0 || stats.bound_nodes>0);
		if (stats.pruned_candidates>=1024 && stats.bound_nodes>0) pruningSeen = 1;

		/* the winner residual is committed to the MA history exactly once */
		TASK_CHECK(ref_cost(stats.parameters, (const int16_t (*)[NB_COEFF])history, lsf, weights, residual, stable)==stats.cost);
		TASK_CHECK(!memcmp(encoder->previousqLSF[0], residual, sizeof(residual)));
		for (j=1; j<4; j++) TASK_CHECK(!memcmp(encoder->previousqLSF[j], history[j-1], sizeof(history[0])));

		/* the continuous decoder agrees on the stabilized LSF, the MA history
		 * and the qLSP, coefficient by coefficient */
		bcg729Decoder(decoder, bitStream, length, 0, 0, 0, output);
		for (i=0; i<NB_COEFF; i++) TASK_CHECK(decoder->lastqLSF[i]==stable[i]);
		for (j=0; j<4; j++) for (i=0; i<NB_COEFF; i++)
			TASK_CHECK(decoder->previousLCodeWord[j][i]==encoder->previousqLSF[j][i]);
		for (i=0; i<NB_COEFF; i++)
			TASK_CHECK(decoder->previousqLSP[i]==encoder->previousqLSPCoefficients[i]);
	}
	TASK_CHECK(pruningSeen); /* at least one frame really prunes 1024 candidates */

	closeBcg729EncoderChannel(encoder);
	closeBcg729DecoderChannel(decoder);
	return 0;
}

/* direct cross-checks of the stabilization mechanisms and of the tie rule,
 * plus a synthetic full-domain search comparison */
static int case_reconstruction_mechanisms(void)
{
	int16_t history[4][NB_COEFF];
	int16_t residualProd[NB_COEFF], stableProd[NB_COEFF];
	int16_t residualRef[NB_COEFF], stableRef[NB_COEFF], presort[NB_COEFF];
	int i, j;

	/* deterministic synthetic entering history */
	for (j=0; j<4; j++) for (i=0; i<NB_COEFF; i++)
		history[j][i] = (int16_t)(6000+977*i+331*j);

	/* cross-split repair: coefficients 4 and 5 closer than GAP1 force a
	 * rearrangement across the L2/L3 split */
	{
		int32_t v[NB_COEFF] = {5000,7000,9000,11000,13000,13003,15000,17000,19000,21000};
		stabilizeLSFVector((const word16_t[]){5000,7000,9000,11000,13000,13003,15000,17000,19000,21000},
			0, (const word16_t (*)[NB_LSP_COEFF])history, residualProd, stableProd);
		ref_stabilize(v, 0, (const int16_t (*)[NB_COEFF])history, residualRef, stableRef, NULL);
		TASK_CHECK(residualRef[4]!=13000 || residualRef[5]!=13003); /* repair really fired */
		TASK_CHECK(!memcmp(residualProd, residualRef, sizeof(residualRef)));
		TASK_CHECK(!memcmp(stableProd, stableRef, sizeof(stableRef)));
	}

	/* sorting: decreasing effective prediction makes the pre-sort qLSF unordered */
	{
		int32_t v[NB_COEFF] = {5000,6000,7000,8000,9000,10000,11000,12000,13000,14000};
		int16_t scrambledHistory[4][NB_COEFF];
		int unordered = 0;
		for (j=0; j<4; j++) for (i=0; i<NB_COEFF; i++)
			scrambledHistory[j][i] = (int16_t)(21000-1400*i);
		stabilizeLSFVector((const word16_t[]){5000,6000,7000,8000,9000,10000,11000,12000,13000,14000},
			1, (const word16_t (*)[NB_LSP_COEFF])scrambledHistory, residualProd, stableProd);
		ref_stabilize(v, 1, (const int16_t (*)[NB_COEFF])scrambledHistory, residualRef, stableRef, presort);
		for (i=1; i<NB_COEFF; i++) if (presort[i]<presort[i-1]) unordered = 1;
		TASK_CHECK(unordered); /* the sort really has work to do */
		TASK_CHECK(!memcmp(residualProd, residualRef, sizeof(residualRef)));
		TASK_CHECK(!memcmp(stableProd, stableRef, sizeof(stableRef)));
	}

	/* low limit: strongly negative history pulls the smallest qLSF below 40 */
	{
		int32_t v[NB_COEFF] = {5000,7000,9000,11000,13000,15000,17000,19000,21000,23000};
		int16_t lowHistory[4][NB_COEFF];
		for (j=0; j<4; j++) for (i=0; i<NB_COEFF; i++) lowHistory[j][i] = (int16_t)(-30000+211*i);
		stabilizeLSFVector((const word16_t[]){5000,7000,9000,11000,13000,15000,17000,19000,21000,23000},
			0, (const word16_t (*)[NB_LSP_COEFF])lowHistory, residualProd, stableProd);
		ref_stabilize(v, 0, (const int16_t (*)[NB_COEFF])lowHistory, residualRef, stableRef, presort);
		TASK_CHECK(presort[0]<40 || stableRef[0]==40); /* the low limit really fired */
		TASK_CHECK(stableRef[0]==40);
		TASK_CHECK(!memcmp(residualProd, residualRef, sizeof(residualRef)));
		TASK_CHECK(!memcmp(stableProd, stableRef, sizeof(stableRef)));
	}

	/* upper limit and minimum distance cascade: flat high vector and history
	 * push the qLSF above 25681, the repair then spreads the flat vector */
	{
		int32_t v[NB_COEFF] = {26000,26000,26000,26000,26000,26000,26000,26000,26000,26000};
		int16_t highHistory[4][NB_COEFF];
		for (j=0; j<4; j++) for (i=0; i<NB_COEFF; i++) highHistory[j][i] = (int16_t)(32000-137*i);
		stabilizeLSFVector((const word16_t[]){26000,26000,26000,26000,26000,26000,26000,26000,26000,26000},
			1, (const word16_t (*)[NB_LSP_COEFF])highHistory, residualProd, stableProd);
		ref_stabilize(v, 1, (const int16_t (*)[NB_COEFF])highHistory, residualRef, stableRef, presort);
		TASK_CHECK(presort[NB_COEFF-1]>25681); /* the upper limit really has work to do */
		TASK_CHECK(stableRef[NB_COEFF-1]==25681);
		TASK_CHECK(!memcmp(residualProd, residualRef, sizeof(residualRef)));
		TASK_CHECK(!memcmp(stableProd, stableRef, sizeof(stableRef)));
	}

	/* minimum distance cascade: a flat mid-range vector is spread by the
	 * 321 minimum distance repair without touching the limits */
	{
		int32_t v[NB_COEFF] = {12000,12000,12000,12000,12000,12000,12000,12000,12000,12000};
		int16_t flatHistory[4][NB_COEFF];
		for (j=0; j<4; j++) for (i=0; i<NB_COEFF; i++) flatHistory[j][i] = (int16_t)(12000+53*i);
		stabilizeLSFVector((const word16_t[]){12000,12000,12000,12000,12000,12000,12000,12000,12000,12000},
			0, (const word16_t (*)[NB_LSP_COEFF])flatHistory, residualProd, stableProd);
		ref_stabilize(v, 0, (const int16_t (*)[NB_COEFF])flatHistory, residualRef, stableRef, presort);
		for (i=1; i<NB_COEFF; i++) TASK_CHECK(stableRef[i]-stableRef[i-1]>=321); /* repair cascaded */
		TASK_CHECK(!memcmp(residualProd, residualRef, sizeof(residualRef)));
		TASK_CHECK(!memcmp(stableProd, stableRef, sizeof(stableRef)));
	}

	/* tie rule: with all zero weights every tuple costs 0, the
	 * lexicographically smallest tuple (0,0,0,0) must win */
	{
		word16_t lsfWord[NB_COEFF];
		uword16_t zeroWeights[NB_COEFF];
		uint16_t parameters[4];
		word16_t winnerResidual[NB_COEFF], winnerStable[NB_COEFF];
		bcg729LSFSearchStats stats;
		for (i=0; i<NB_COEFF; i++) { lsfWord[i] = (word16_t)(1000+2000*i); zeroWeights[i] = 0; }
		exactLSFSearch(lsfWord, zeroWeights, (const word16_t (*)[NB_LSP_COEFF])history,
			parameters, winnerResidual, winnerStable, &stats);
		TASK_CHECK(parameters[0]==0 && parameters[1]==0 && parameters[2]==0 && parameters[3]==0);
		TASK_CHECK(stats.cost==0);
		TASK_CHECK(stats.valid==1 && stats.leaf_evaluations>0);
		TASK_CHECK(stats.leaf_evaluations+stats.pruned_candidates==TOTAL_TUPLES);
	}

	/* synthetic full domain: the production search matches the slow
	 * exhaustive reference on data that never went through the encoder */
	{
		int16_t lsf[NB_COEFF];
		uint16_t weights[NB_COEFF], bestTuple[4];
		uint64_t bestCost;
		word16_t lsfWord[NB_COEFF];
		uword16_t weightsWord[NB_COEFF];
		uint16_t parameters[4];
		word16_t winnerResidual[NB_COEFF], winnerStable[NB_COEFF];
		bcg729LSFSearchStats stats;
		for (i=0; i<NB_COEFF; i++) {
			lsf[i] = (int16_t)(900+2300*i+((i*37)%251));
			weights[i] = (uint16_t)(2048+((i*913)%13000));
			lsfWord[i] = (word16_t)lsf[i];
			weightsWord[i] = (uword16_t)weights[i];
		}
		exactLSFSearch(lsfWord, weightsWord, (const word16_t (*)[NB_LSP_COEFF])history,
			parameters, winnerResidual, winnerStable, &stats);
		ref_exhaustive(lsf, weights, (const int16_t (*)[NB_COEFF])history, bestTuple, &bestCost);
		TASK_CHECK(!memcmp(parameters, bestTuple, sizeof(bestTuple)));
		TASK_CHECK(stats.cost==bestCost);
		TASK_CHECK(stats.leaf_evaluations+stats.pruned_candidates==TOTAL_TUPLES);
		/* winner residual and stabilized vector match the independent rebuild */
		{
			int16_t refResidual[NB_COEFF], refStable[NB_COEFF];
			TASK_CHECK(ref_cost(bestTuple, (const int16_t (*)[NB_COEFF])history, lsf, weights, refResidual, refStable)==bestCost);
			TASK_CHECK(!memcmp(winnerResidual, refResidual, sizeof(refResidual)));
			TASK_CHECK(!memcmp(winnerStable, refStable, sizeof(refStable)));
		}
	}
	return 0;
}

/******************************************************************/
/* bounds                                                         */
/******************************************************************/

/* audit every subset node the production search actually processes on the
 * real 16 frame stream: conservative bounds, sound prune decisions, exact
 * accounting, and no lost optimum or lexicographically smaller equivalent */
static int case_subset_bounds_soundness(void)
{
	bcg729EncoderChannelContextStruct *encoder = initBcg729EncoderChannel(0);
	bcg729LSFSearchStats stats;
	unsigned frame, node;
	int pruningSeen = 0, widePruneSeen = 0;

	TASK_CHECK(encoder!=NULL);
	TASK_CHECK(bcg729EncoderSetLSFSearch(encoder,1)==0);

	for (frame=0; frame<16; frame++) {
		int16_t input[80], lsf[NB_COEFF];
		int16_t history[4][NB_COEFF];
		uint16_t weights[NB_COEFF], bestTuple[4];
		uint8_t bitStream[10], length = 0;
		uint64_t bestCost, prunedSum = 0;

		memcpy(history, encoder->previousqLSF, sizeof(history));
		obsArmed = 1;
		task_input(frame, input);
		bcg729Encoder(encoder, input, bitStream, &length);
		obsArmed = 0;
		TASK_CHECK(length==10);
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(encoder,&stats)==0 && stats.valid==1);

		/* the observers saw exactly the independently derived frame data */
		ref_analysis(encoder->previousLSPCoefficients, lsf, weights);
		TASK_CHECK(!memcmp(obsLSF, lsf, sizeof(lsf)));
		TASK_CHECK(!memcmp(obsWeights, weights, sizeof(weights)));
		TASK_CHECK(!memcmp(obsHistory, history, sizeof(history)));

		/* independent optimum for this frame */
		ref_exhaustive(lsf, weights, (const int16_t (*)[NB_COEFF])history, bestTuple, &bestCost);
		TASK_CHECK(stats.cost==bestCost && !memcmp(stats.parameters, bestTuple, sizeof(bestTuple)));

		/* checkable record of every processed subset node */
		TASK_CHECK(obsNodeCount==stats.bound_nodes);
		TASK_CHECK(obsLeafCount==stats.leaf_evaluations);
		for (node=0; node<obsNodeCount; node++) {
			uint64_t nodeMin = ref_range_minimum(obsNodes[node].lo, obsNodes[node].hi,
				lsf, weights, (const int16_t (*)[NB_COEFF])history, NULL);
			uint64_t nodeSize = (uint64_t)(obsNodes[node].hi[0]-obsNodes[node].lo[0]+1)
				*(obsNodes[node].hi[1]-obsNodes[node].lo[1]+1)
				*(obsNodes[node].hi[2]-obsNodes[node].lo[2]+1)
				*(obsNodes[node].hi[3]-obsNodes[node].lo[3]+1);
			TASK_CHECK(nodeSize>1); /* only non-singleton subsets get bounds */
			/* the bound never exceeds the true node minimum: no optimum can be lost */
			TASK_CHECK(obsNodes[node].bound<=nodeMin);
			/* the recorded decision matches the recorded bound and best cost */
			TASK_CHECK(obsNodes[node].pruned==(obsNodes[node].bound>=obsNodes[node].best));
			if (obsNodes[node].pruned) {
				uint16_t t[4];
				prunedSum += nodeSize;
				if (nodeSize>=1024) widePruneSeen = 1;
				/* no excluded tuple beats the final winner, and equivalent
				 * tuples inside are lexicographically larger than it */
				TASK_CHECK(nodeMin>=bestCost);
				for (t[0]=obsNodes[node].lo[0]; t[0]<=obsNodes[node].hi[0]; t[0]++)
					for (t[1]=obsNodes[node].lo[1]; t[1]<=obsNodes[node].hi[1]; t[1]++)
						for (t[2]=obsNodes[node].lo[2]; t[2]<=obsNodes[node].hi[2]; t[2]++)
							for (t[3]=obsNodes[node].lo[3]; t[3]<=obsNodes[node].hi[3]; t[3]++) {
								uint64_t cost = ref_cost(t, (const int16_t (*)[NB_COEFF])history, lsf, weights, NULL, NULL);
								TASK_CHECK(cost>=bestCost);
								if (cost==bestCost) TASK_CHECK(tuple_lex_compare(t, bestTuple)>0);
							}
			}
		}
		TASK_CHECK(prunedSum==stats.pruned_candidates);
		TASK_CHECK(stats.leaf_evaluations+stats.pruned_candidates==TOTAL_TUPLES);
		if (stats.pruned_candidates>=1024) pruningSeen = 1;
	}
	TASK_CHECK(pruningSeen); /* at least one frame really prunes 1024 candidates */
	TASK_CHECK(widePruneSeen); /* at least one pruned non-singleton node covers 1024 tuples */

	closeBcg729EncoderChannel(encoder);
	return 0;
}

/* every small domain of frame 0: the subset bound never excludes the domain
 * optimum nor a lexicographically smaller equivalent, and singleton bounds
 * are exact */
static int case_small_domain_safety(void)
{
	bcg729EncoderChannelContextStruct *encoder = initBcg729EncoderChannel(0);
	int16_t input[80], lsf[NB_COEFF];
	int16_t history[4][NB_COEFF];
	uint16_t weights[NB_COEFF], bestTuple[4];
	uint8_t bitStream[10], length = 0;
	uint64_t bestCost;
	word16_t minL2L3[NB_COEFF], maxL2L3[NB_COEFF];
	uint16_t L0, l1, l2;
	int i, k;

	TASK_CHECK(encoder!=NULL);
	TASK_CHECK(bcg729EncoderSetLSFSearch(encoder,1)==0);
	memcpy(history, encoder->previousqLSF, sizeof(history));
	task_input(0, input);
	bcg729Encoder(encoder, input, bitStream, &length);
	TASK_CHECK(length==10);
	ref_analysis(encoder->previousLSPCoefficients, lsf, weights);
	ref_exhaustive(lsf, weights, (const int16_t (*)[NB_COEFF])history, bestTuple, &bestCost);
	TASK_CHECK(bestCost==TASK_FIRST_COST && !memcmp(bestTuple, task_first_best, sizeof(bestTuple)));
	closeBcg729EncoderChannel(encoder);

	for (i=0; i<NB_COEFF; i++) {
		word16_t columnMin = L2L3[0][i], columnMax = L2L3[0][i];
		for (k=1; k<L2_RANGE; k++) {
			if (L2L3[k][i]<columnMin) columnMin = L2L3[k][i];
			if (L2L3[k][i]>columnMax) columnMax = L2L3[k][i];
		}
		minL2L3[i] = columnMin;
		maxL2L3[i] = columnMax;
	}

	/* all 256 (L0,l1) domains of 1024 tuples and all 8192 (L0,l1,l2) domains
	 * of 32 tuples: the bound is everywhere conservative, and whenever it
	 * would allow pruning, no optimum or lexicographically smaller equivalent
	 * sits inside the domain */
	for (L0=0; L0<L0_RANGE; L0++) {
		for (l1=0; l1<L1_RANGE; l1++) {
			word16_t loV[NB_COEFF], hiV[NB_COEFF];
			uint64_t bound, nodeMin;
			uint16_t loTuple[4], hiTuple[4];
			for (i=0; i<NB_COEFF; i++) {
				loV[i] = (word16_t)(L1[l1][i]+minL2L3[i]);
				hiV[i] = (word16_t)(L1[l1][i]+maxL2L3[i]);
			}
			bound = subsetLowerBound(loV, hiV, L0, (const word16_t (*)[NB_LSP_COEFF])history,
				(const word16_t *)lsf, (const uword16_t *)weights);
			loTuple[0] = L0; loTuple[1] = l1; loTuple[2] = 0; loTuple[3] = 0;
			hiTuple[0] = L0; hiTuple[1] = l1; hiTuple[2] = L2_RANGE-1; hiTuple[3] = L3_RANGE-1;
			nodeMin = ref_range_minimum(loTuple, hiTuple, lsf, weights,
				(const int16_t (*)[NB_COEFF])history, NULL);
			TASK_CHECK(bound<=nodeMin);
			if (bound>=bestCost) {
				uint16_t t[4];
				TASK_CHECK(nodeMin>=bestCost);
				for (t[0]=L0; t[0]<=L0; t[0]++)
					for (t[1]=l1; t[1]<=l1; t[1]++)
						for (t[2]=0; t[2]<L2_RANGE; t[2]++)
							for (t[3]=0; t[3]<L3_RANGE; t[3]++) {
								uint64_t cost = ref_cost(t, (const int16_t (*)[NB_COEFF])history, lsf, weights, NULL, NULL);
								TASK_CHECK(cost>=bestCost);
								if (cost==bestCost) TASK_CHECK(tuple_lex_compare(t, bestTuple)>0);
							}
			}
			for (l2=0; l2<L2_RANGE; l2++) {
				for (i=0; i<NB_COEFF/2; i++) {
					loV[i] = (word16_t)(L1[l1][i]+L2L3[l2][i]);
					hiV[i] = loV[i];
				}
				for (i=NB_COEFF/2; i<NB_COEFF; i++) {
					loV[i] = (word16_t)(L1[l1][i]+minL2L3[i]);
					hiV[i] = (word16_t)(L1[l1][i]+maxL2L3[i]);
				}
				bound = subsetLowerBound(loV, hiV, L0, (const word16_t (*)[NB_LSP_COEFF])history,
					(const word16_t *)lsf, (const uword16_t *)weights);
				loTuple[2] = l2; hiTuple[2] = l2;
				nodeMin = ref_range_minimum(loTuple, hiTuple, lsf, weights,
					(const int16_t (*)[NB_COEFF])history, NULL);
				TASK_CHECK(bound<=nodeMin);
				if (bound>=bestCost) TASK_CHECK(nodeMin>=bestCost);
			}
		}
	}

	/* singleton domains: the bound collapses to the exact stabilized cost */
	{
		uint32_t sample;
		for (sample=0; sample<977; sample++) {
			uint16_t tuple[4];
			word16_t v[NB_COEFF];
			uint64_t bound;
			tuple[0] = (uint16_t)(sample&1);
			tuple[1] = (uint16_t)((sample*37+11)%L1_RANGE);
			tuple[2] = (uint16_t)((sample*13+5)%L2_RANGE);
			tuple[3] = (uint16_t)((sample*7+3)%L3_RANGE);
			for (i=0; i<NB_COEFF/2; i++) v[i] = (word16_t)(L1[tuple[1]][i]+L2L3[tuple[2]][i]);
			for (i=NB_COEFF/2; i<NB_COEFF; i++) v[i] = (word16_t)(L1[tuple[1]][i]+L2L3[tuple[3]][i]);
			bound = subsetLowerBound(v, v, tuple[0], (const word16_t (*)[NB_LSP_COEFF])history,
				(const word16_t *)lsf, (const uword16_t *)weights);
			TASK_CHECK(bound==ref_cost(tuple, (const int16_t (*)[NB_COEFF])history, lsf, weights, NULL, NULL));
		}
		/* the two documented witness tuples as singletons */
		for (k=0; k<2; k++) {
			const uint16_t *tuple = k?task_first_old:task_first_best;
			word16_t v[NB_COEFF];
			uint64_t bound;
			for (i=0; i<NB_COEFF/2; i++) v[i] = (word16_t)(L1[tuple[1]][i]+L2L3[tuple[2]][i]);
			for (i=NB_COEFF/2; i<NB_COEFF; i++) v[i] = (word16_t)(L1[tuple[1]][i]+L2L3[tuple[3]][i]);
			bound = subsetLowerBound(v, v, tuple[0], (const word16_t (*)[NB_LSP_COEFF])history,
				(const word16_t *)lsf, (const uword16_t *)weights);
			TASK_CHECK(bound==(k?TASK_FIRST_OLD_COST:TASK_FIRST_COST));
		}
	}
	return 0;
}

/******************************************************************/
/* history                                                        */
/******************************************************************/

/* switching modes back and forth never clears analysis or prediction
 * history, every successful set resets the statistics, invalid modes leave
 * the state untouched and encoding can continue */
static int case_mode_switching(void)
{
	bcg729EncoderChannelContextStruct *a = initBcg729EncoderChannel(0);
	bcg729EncoderChannelContextStruct *b = initBcg729EncoderChannel(0);
	bcg729LSFSearchStats stats, saved;
	int16_t input[80];
	uint8_t bitStreamA[10], bitStreamB[10], lengthA = 0, lengthB = 0;
	unsigned frame;

	TASK_CHECK(a!=NULL && b!=NULL);

	/* a: exact mode for 4 frames; b: same mode for every encoded frame but
	 * with useless switches in between: the bitstreams must be identical,
	 * proving the switch keeps analysis and prediction history intact */
	TASK_CHECK(bcg729EncoderSetLSFSearch(a,1)==0);
	TASK_CHECK(bcg729EncoderSetLSFSearch(b,1)==0);
	for (frame=0; frame<4; frame++) {
		task_input(frame, input);
		bcg729Encoder(a, input, bitStreamA, &lengthA);
		bcg729Encoder(b, input, bitStreamB, &lengthB);
		TASK_CHECK(lengthA==10 && lengthB==10);
		TASK_CHECK(!memcmp(bitStreamA, bitStreamB, 10));
		TASK_CHECK(bcg729EncoderSetLSFSearch(b,0)==0);
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(b,&stats)==0 && stats.valid==0);
		TASK_CHECK(bcg729EncoderSetLSFSearch(b,1)==0);
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(b,&stats)==0 && stats.valid==0);
	}

	/* legacy frames leave the (reset) statistics alone */
	TASK_CHECK(bcg729EncoderSetLSFSearch(b,0)==0);
	task_input(4, input);
	bcg729Encoder(b, input, bitStreamB, &lengthB); /* encoded in legacy mode 0 */
	TASK_CHECK(lengthB==10);
	TASK_CHECK(bcg729EncoderGetLSFSearchStats(b,&stats)==0 && stats.valid==0);
	TASK_CHECK(bcg729EncoderSetLSFSearch(b,1)==0);
	task_input(5, input);
	bcg729Encoder(b, input, bitStreamB, &lengthB);
	TASK_CHECK(bcg729EncoderGetLSFSearchStats(b,&stats)==0 && stats.valid==1);
	saved = stats;

	/* invalid modes are rejected without touching the current state, and
	 * encoding continues with the previous mode afterwards */
	TASK_CHECK(bcg729EncoderSetLSFSearch(b,2)==-1);
	TASK_CHECK(bcg729EncoderSetLSFSearch(b,-1)==-1);
	TASK_CHECK(bcg729EncoderSetLSFSearch(b,100)==-1);
	TASK_CHECK(bcg729EncoderSetLSFSearch(NULL,1)==-1);
	TASK_CHECK(bcg729EncoderGetLSFSearchStats(b,&stats)==0);
	TASK_CHECK(stats_equal(&stats,&saved));
	task_input(6, input);
	bcg729Encoder(b, input, bitStreamB, &lengthB);
	TASK_CHECK(lengthB==10);
	TASK_CHECK(bcg729EncoderGetLSFSearchStats(b,&stats)==0 && stats.valid==1);

	/* NULL output pointers are rejected without writing anything */
	memset(&stats, 0xa5, sizeof(stats));
	saved = stats;
	TASK_CHECK(bcg729EncoderGetLSFSearchStats(NULL,&stats)==-1);
	TASK_CHECK(!memcmp(&stats, &saved, sizeof(stats)));
	TASK_CHECK(bcg729EncoderGetLSFSearchStats(b,NULL)==-1);

	/* a fresh instance starts with invalid statistics */
	{
		bcg729EncoderChannelContextStruct *fresh = initBcg729EncoderChannel(0);
		TASK_CHECK(fresh!=NULL);
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(fresh,&stats)==0 && stats.valid==0);
		closeBcg729EncoderChannel(fresh);
	}

	closeBcg729EncoderChannel(a);
	closeBcg729EncoderChannel(b);
	return 0;
}

/* two instances used concurrently do not interfere: the legacy stream is
 * bit-identical to a single-instance legacy run, the exact stream is
 * bit-identical to a single-instance exact run */
static int case_dual_instances(void)
{
	bcg729EncoderChannelContextStruct *legacyA = initBcg729EncoderChannel(0);
	bcg729EncoderChannelContextStruct *exactA = initBcg729EncoderChannel(0);
	bcg729EncoderChannelContextStruct *legacyB = initBcg729EncoderChannel(0);
	bcg729EncoderChannelContextStruct *exactB = initBcg729EncoderChannel(0);
	bcg729LSFSearchStats stats;
	int16_t input[80];
	uint8_t streamLegacyA[16][10], streamExactA[16][10], bitStream[10], length = 0;
	unsigned frame;
	int exactDiffers = 0;

	TASK_CHECK(legacyA!=NULL && exactA!=NULL && legacyB!=NULL && exactB!=NULL);
	TASK_CHECK(bcg729EncoderSetLSFSearch(exactA,1)==0);
	TASK_CHECK(bcg729EncoderSetLSFSearch(exactB,1)==0);

	/* interleaved encoding on the two instances */
	for (frame=0; frame<16; frame++) {
		task_input(frame, input);
		bcg729Encoder(legacyA, input, streamLegacyA[frame], &length);
		TASK_CHECK(length==10);
		bcg729Encoder(exactA, input, streamExactA[frame], &length);
		TASK_CHECK(length==10);
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(exactA,&stats)==0 && stats.valid==1);
		if (memcmp(streamLegacyA[frame], streamExactA[frame], 10)) exactDiffers = 1;
	}
	TASK_CHECK(exactDiffers); /* the exact mode really changes the stream */

	/* single-instance reference runs produce the same bytes */
	for (frame=0; frame<16; frame++) {
		task_input(frame, input);
		bcg729Encoder(legacyB, input, bitStream, &length);
		TASK_CHECK(!memcmp(bitStream, streamLegacyA[frame], 10));
	}
	for (frame=0; frame<16; frame++) {
		task_input(frame, input);
		bcg729Encoder(exactB, input, bitStream, &length);
		TASK_CHECK(!memcmp(bitStream, streamExactA[frame], 10));
	}

	closeBcg729EncoderChannel(legacyA);
	closeBcg729EncoderChannel(exactA);
	closeBcg729EncoderChannel(legacyB);
	closeBcg729EncoderChannel(exactB);
	return 0;
}

/* decode one frame honoring its type: voice (10 bytes), SID (2 bytes) or
 * untransmitted (0 byte, comfort noise from the decoder state) */
static void decode_one_frame(bcg729DecoderChannelContextStruct *decoder, const uint8_t bitStream[10],
	uint8_t length, int16_t output[80])
{
	if (length==10) {
		bcg729Decoder(decoder, bitStream, length, 0, 0, 0, output);
	} else if (length==2) {
		bcg729Decoder(decoder, bitStream, length, 0, 1, 0, output);
	} else {
		bcg729Decoder(decoder, NULL, 0, 0, 1, 0, output);
	}
}

/* VAD/DTX round trip: SID and untransmitted frames keep the original branch
 * and preserve the most recent voice statistics, voice frames refresh them */
static int case_voice_dtx_roundtrip(void)
{
	bcg729EncoderChannelContextStruct *encoder = initBcg729EncoderChannel(1); /* VAD on */
	bcg729DecoderChannelContextStruct *decoder = initBcg729DecoderChannel();
	bcg729LSFSearchStats stats, saved;
	int16_t input[80], silence[80], output[80];
	uint8_t bitStream[10], length;
	unsigned frame, sidSeen = 0, untransmittedSeen = 0, voiceAgainSeen = 0;

	TASK_CHECK(encoder!=NULL && decoder!=NULL);
	TASK_CHECK(bcg729EncoderSetLSFSearch(encoder,1)==0);
	memset(silence, 0, sizeof(silence));
	memset(&saved, 0, sizeof(saved));

	/* voice frames: statistics refresh every frame */
	for (frame=0; frame<40; frame++) {
		task_input(frame%16, input);
		bcg729Encoder(encoder, input, bitStream, &length);
		TASK_CHECK(length==10);
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(encoder,&stats)==0 && stats.valid==1);
		decode_one_frame(decoder, bitStream, length, output);
		TASK_CHECK(!memcmp(encoder->previousqLSF, decoder->previousLCodeWord, sizeof(encoder->previousqLSF)));
		saved = stats;
	}

	/* silence: SID then untransmitted frames, statistics frozen at the last
	 * voice frame ones (the VAD hysteresis first keeps some silence frames
	 * as voice: those still refresh the statistics) */
	for (frame=0; frame<80 && (!sidSeen || !untransmittedSeen); frame++) {
		bcg729Encoder(encoder, silence, bitStream, &length);
		TASK_CHECK(length==2 || length==0 || length==10);
		if (length==2) sidSeen = 1;
		if (length==0) untransmittedSeen = 1;
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(encoder,&stats)==0);
		if (length==10) {
			saved = stats; /* still voice: statistics refresh */
		} else {
			TASK_CHECK(stats_equal(&stats,&saved)); /* last voice statistics preserved */
		}
		decode_one_frame(decoder, bitStream, length, output);
	}
	TASK_CHECK(sidSeen && untransmittedSeen);

	/* voice again: statistics refresh with the new frame */
	for (frame=0; frame<20 && !voiceAgainSeen; frame++) {
		int16_t lsf[NB_COEFF];
		int16_t history[4][NB_COEFF];
		uint16_t weights[NB_COEFF], bestTuple[4];
		uint64_t bestCost;
		memcpy(history, encoder->previousqLSF, sizeof(history));
		task_input(frame, input);
		bcg729Encoder(encoder, input, bitStream, &length);
		decode_one_frame(decoder, bitStream, length, output);
		if (length!=10) continue;
		voiceAgainSeen = 1;
		TASK_CHECK(bcg729EncoderGetLSFSearchStats(encoder,&stats)==0 && stats.valid==1);
		/* the refreshed statistics match the independent exhaustive reference
		 * computed from the post-DTX history */
		ref_analysis(encoder->previousLSPCoefficients, lsf, weights);
		ref_exhaustive(lsf, weights, (const int16_t (*)[NB_COEFF])history, bestTuple, &bestCost);
		TASK_CHECK(stats.cost==bestCost && !memcmp(stats.parameters, bestTuple, sizeof(bestTuple)));
		TASK_CHECK(stats.leaf_evaluations+stats.pruned_candidates==TOTAL_TUPLES);
	}
	TASK_CHECK(voiceAgainSeen);

	closeBcg729EncoderChannel(encoder);
	closeBcg729DecoderChannel(decoder);
	return 0;
}

/******************************************************************/
const struct task_case task_cases[] = {
	{"optimality", "first_frame_witness", case_first_frame_witness},
	{"optimality", "stream_exhaustive_reference", case_stream_exhaustive_reference},
	{"optimality", "reconstruction_mechanisms", case_reconstruction_mechanisms},
	{"bounds", "subset_bounds_soundness", case_subset_bounds_soundness},
	{"bounds", "small_domain_safety", case_small_domain_safety},
	{"history", "mode_switching", case_mode_switching},
	{"history", "dual_instances", case_dual_instances},
	{"history", "voice_dtx_roundtrip", case_voice_dtx_roundtrip},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
