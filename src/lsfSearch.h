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
#ifndef BCG729_INTERNAL_LSF_SEARCH_H
#define BCG729_INTERNAL_LSF_SEARCH_H

#include "typedef.h"
#include "codecParameters.h"
#include "bcg729/lsfSearch.h"

/*****************************************************************************/
/* exactLSFSearch : exact LSF quantization search over the whole             */
/*      (L0,L1,L2,L3) in [0,1]x[0,127]x[0,31]x[0,31] domain (262144 tuples). */
/*      Every candidate is rebuilt from the entering MA history through the  */
/*      decoder stabilization chain (two GAP rearrangements, MA prediction   */
/*      with fixed point rounding, sort, low limit on coefficient 0, minimum */
/*      distance repair, upper limit) and scored with                        */
/*      sum(weights[i]*(stable_qLSF[i]-LSF[i])^2) accumulated in uint64.     */
/*      Ties are broken by lexicographic order of the tuple.                 */
/*      The search itself is read only: nothing in the encoder state is      */
/*      modified, only output buffers are written.                           */
/*    parameters:                                                            */
/*      -(i) LSF : 10 LSF coefficients in Q2.13 from the analysis            */
/*      -(i) weights : 10 weights in Q11 as computed by LSPQuantization      */
/*      -(i) previousqLSF : entering 4 rows MA prediction history in Q2.13   */
/*      -(o) parameters : winning tuple L0, L1, L2, L3                       */
/*      -(o) winnerResidual : winner rearranged quantizer output in Q2.13,   */
/*           this is the vector to commit to the MA prediction history       */
/*      -(o) winnerStableLSF : winner stabilized qLSF in Q2.13               */
/*      -(o) stats : search statistics (valid is set to 1)                   */
/*****************************************************************************/
void exactLSFSearch(const word16_t LSF[NB_LSP_COEFF], const uword16_t weights[NB_LSP_COEFF],
	const word16_t previousqLSF[MA_MAX_K][NB_LSP_COEFF],
	uint16_t parameters[4], word16_t winnerResidual[NB_LSP_COEFF], word16_t winnerStableLSF[NB_LSP_COEFF],
	bcg729LSFSearchStats *stats);

#ifdef BCG729_LSF_SEARCH_OBSERVERS
/* Test-only observation points. They are referenced only when the search is
 * compiled with BCG729_LSF_SEARCH_OBSERVERS defined, the normal library build
 * never exports them. The observer functions are provided by the test code. */
/* called once per search with the analysis LSF, the Q11 weights and the entering MA history */
void bcg729TestLSFSearchFrame(const word16_t LSF[NB_LSP_COEFF], const uword16_t weights[NB_LSP_COEFF],
	const word16_t previousqLSF[MA_MAX_K][NB_LSP_COEFF]);
/* called for every processed non-singleton subset: tuple range [minTuple,maxTuple],
 * computed lower bound, best cost known at that time and the prune decision */
void bcg729TestLSFSearchBound(const uint16_t minTuple[4], const uint16_t maxTuple[4],
	uint64_t lowerBound, uint64_t bestCost, int pruned);
/* called for every fully reconstructed tuple with its stabilized cost */
void bcg729TestLSFSearchLeaf(const uint16_t tuple[4], uint64_t cost);
#endif

#endif /* ifndef BCG729_INTERNAL_LSF_SEARCH_H */
