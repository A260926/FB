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
#ifndef BCG729_LSF_SEARCH_H
#define BCG729_LSF_SEARCH_H
#include <stdint.h>
#include "bcg729/encoder.h"

/* Statistics of the LSF search performed for the most recently encoded voice
 * frame. All counters refer to that single frame only. */
typedef struct {
	uint8_t valid; /* 0: no exact-search voice frame encoded since the last successful mode set, 1: statistics below are meaningful */
	uint16_t parameters[4]; /* winning L0, L1, L2, L3 of the last exact search */
	uint64_t cost, /* winning stabilized weighted cost: sum(weights[i]*(stable_qLSF[i]-LSF[i])^2) accumulated in uint64 */
		leaf_evaluations, /* distinct (L0,L1,L2,L3) tuples fully reconstructed through the stabilization chain */
		pruned_candidates, /* tuples safely excluded by subset lower bounds without full reconstruction */
		bound_nodes; /* non-singleton codeword subsets for which a lower bound was actually computed */
} bcg729LSFSearchStats;

/*****************************************************************************/
/* bcg729EncoderSetLSFSearch : select the LSF quantization search mode       */
/*    parameters:                                                            */
/*      -(i) encoderChannelContext : the encoder channel context             */
/*      -(i) mode : 0 = legacy fast selection (default),                     */
/*                  1 = exact search over all (L0,L1,L2,L3) tuples           */
/*    return value : 0 on success, -1 on NULL context or invalid mode        */
/*                   (invalid calls leave the previous state untouched)      */
/*    A successful call resets the search statistics (valid=0); the next     */
/*    voice frame is encoded with the newly selected mode. Analysis and      */
/*    prediction history are never modified by this function.                */
/*****************************************************************************/
BCG729_VISIBILITY int bcg729EncoderSetLSFSearch(bcg729EncoderChannelContextStruct *encoderChannelContext, int mode);

/*****************************************************************************/
/* bcg729EncoderGetLSFSearchStats : retrieve the LSF search statistics of    */
/*      the most recently encoded voice frame                                */
/*    parameters:                                                            */
/*      -(i) encoderChannelContext : the encoder channel context             */
/*      -(o) stats : statistics snapshot, written only on success            */
/*    return value : 0 on success, -1 on NULL argument (stats not written)   */
/*****************************************************************************/
BCG729_VISIBILITY int bcg729EncoderGetLSFSearchStats(const bcg729EncoderChannelContextStruct *encoderChannelContext, bcg729LSFSearchStats *stats);

#endif /* ifndef BCG729_LSF_SEARCH_H */
