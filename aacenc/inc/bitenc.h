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
	File:		bitenc.h

	Content:	Bitstream encoder structure and functions

*******************************************************************************/

#ifndef _BITENC_H
#define _BITENC_H

#include "qc_data.h"
#include "tns.h"
#include "channel_map.h"
#include "interface.h"

struct BITSTREAMENCODER_INIT
{
  Word16 nChannels;
  Word32 bitrate;
  Word32 sampleRate;
  Word16 profile;
};



Word16 WriteBitstream (HANDLE_BIT_BUF hBitstream,
                       ELEMENT_INFO elInfo,
                       QC_OUT *qcOut,
                       PSY_OUT *psyOut,
                       Word16 *globUsedBits,
                       const UWord8 *ancBytes,
					   Word16 samplerate
                       );

/* ---- task3 fixed 3.0 layout (SCE C + CPE L/R in one access unit) ---- */
/* Write the 56-bit ADTS header with channelConfiguration=3 and a placeholder
 * frame_length (patch it afterwards with Task3PatchAdtsLength). */
Word32 WriteTask3AdtsHeader(HANDLE_BIT_BUF hBitstream, Word16 sampIndex);

/* Patch the 13-bit ADTS frame_length field (bits 30..42) of an already
 * written header.  frameBytes is the total access-unit length incl. header. */
void Task3PatchAdtsLength(UWord8 *outBytes, Word32 frameBytes);

/* Write one SCE (center) element with explicit tag; returns bits written. */
Word32 WriteTask3SceElement(HANDLE_BIT_BUF hBitstream,
                            Word16 instanceTag,
                            QC_OUT_CHANNEL *qcOutChannel,
                            PSY_OUT_CHANNEL *psyOutChannel);

/* Write one CPE (left/right) element with common window and its MS info;
 * returns bits written.  qc/psy arrays index [0]=L [1]=R relative to the
 * pair. */
Word32 WriteTask3CpeElement(HANDLE_BIT_BUF hBitstream,
                            Word16 instanceTag,
                            QC_OUT_CHANNEL qcOutChannel[2],
                            PSY_OUT_CHANNEL psyOutChannel[2],
                            PSY_OUT_ELEMENT *psyOutElement);

/* Single shared frame tail: fill element(s) + ID_END + byte alignment.
 * fillBits is the exact fill count (7 + 8*payloadBytes, or 0 for none). */
Word32 WriteTask3FrameTail(HANDLE_BIT_BUF hBitstream, Word32 fillBits);

#endif /* _BITENC_H */
