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
	File:		surround3.h

	Content:	3.0 (C + L/R) fixed-layout AAC-LC encoding. The center channel
	            is coded as an SCE (tag 0) and the L/R pair as a CPE (tag 0),
	            both sharing one frame average budget, byte compensation phase
	            and a single real bit reservoir.

*******************************************************************************/

#ifndef _SURROUND3_H_
#define _SURROUND3_H_

#include "typedef.h"
#include "aacenc_core.h"

/* Initialize the 3.0 psychoacoustic/quantizer state inside an encoder handle.
 * Returns 0 on success. */
Word16 Surround3Open(AAC_ENCODER *hAacEnc, const AACENC_CONFIG config);

/* Encode one 1024-sample interleaved (C,L,R) PCM frame into outBytes.
 * The bitstream layout (ADTS channel_configuration=3, SCE then CPE, a single
 * END/fill/alignment) and the shared budget bookkeeping are handled here. */
Word16 Surround3Encode(AAC_ENCODER *hAacEnc,
                       Word16 *timeSignal,
                       UWord8 *outBytes,
                       VO_U32 *numOutBytes);

/* Release per-instance scratch memory owned by the 3.0 path. */
void Surround3Close(AAC_ENCODER *hAacEnc, VO_MEM_OPERATOR *pMemOP);

/* Test-only, read-only observation of the shared budget ledger. */
typedef struct {
	Word64 phase;          /* running byte-compensation phase (in bit units) */
	Word32 averageBytes;   /* average budget granted to the current frame */
	Word32 averageBits;    /* average budget in bits */
	Word32 reservoirBits;  /* single shared reservoir level entering the frame */
	Word32 reservoirMax;   /* reservoir upper limit */
	Word32 frameCapBits;   /* per-frame hard cap */
} SURROUND3_LEDGER;

Word16 Surround3GetLedger(const AAC_ENCODER *hAacEnc, SURROUND3_LEDGER *ledger);

#endif /* _SURROUND3_H_ */
