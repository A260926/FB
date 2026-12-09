/*
 * Copyright (c) 2011 Apple Inc. All rights reserved.
 *
 * @APPLE_APACHE_LICENSE_HEADER_START@
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * @APPLE_APACHE_LICENSE_HEADER_END@
 */

/*=============================================================================
    File:		ALACBitUtilities.h

	$NoKeywords: $
=============================================================================*/

#ifndef __ALACBITUTILITIES_H
#define __ALACBITUTILITIES_H

#include <stdint.h>

#ifndef MIN
#define MIN(x, y) 			( (x)<(y) ?(x) :(y) )
#endif //MIN
#ifndef MAX
#define MAX(x, y) 			( (x)>(y) ?(x): (y) )
#endif //MAX

#ifndef nil
#define nil NULL
#endif

#define RequireAction(condition, action)			if (!(condition)) { action }
#define RequireActionSilent(condition, action)			if (!(condition)) { action }
#define RequireNoErr(condition, action)			if ((condition)) { action }

#ifdef __cplusplus
extern "C" {
#endif

enum
{
    ALAC_noErr = 0
};


typedef enum
{

    ID_SCE = 0,						/* Single Channel Element   */
    ID_CPE = 1,						/* Channel Pair Element     */
    ID_CCE = 2,						/* Coupling Channel Element */
    ID_LFE = 3,						/* LFE Channel Element      */
    ID_DSE = 4,						/* not yet supported        */
    ID_PCE = 5,
    ID_FIL = 6,
    ID_END = 7
} ELEMENT_TYPE;

// types
typedef struct BitBuffer
{
	uint8_t *		cur;
	uint8_t *		end;
	uint32_t		bitIndex;
	uint32_t		byteSize;

} BitBuffer;

/*
	BitBuffer routines
	- these routines take a fixed size buffer and read/write to it
	- all read routines honour the exact end of the buffer: a read that would
	  cross the end returns 0 and flags the buffer via BitBufferHasOverflow().
	  Callers must check the flag (or validate their frame lengths) because no
	  byte past the end of a packet buffer is ever dereferenced.
*/
void	BitBufferInit( BitBuffer * bits, uint8_t * buffer, uint32_t byteSize );

/*
	Bounded reads. numBits must be in [1,16] for BitBufferRead and in [1,8] for
	BitBufferReadSmall. Reading past the end yields zero and latches overflow.
*/
uint32_t	BitBufferRead( BitBuffer * bits, uint8_t numBits );
uint8_t	BitBufferReadSmall( BitBuffer * bits, uint8_t numBits );
uint8_t	BitBufferReadOne( BitBuffer * bits );
uint32_t	BitBufferPeek( BitBuffer * bits, uint8_t numBits );
uint32_t	BitBufferPeekOne( BitBuffer * bits );
uint32_t	BitBufferUnpackBERSize( BitBuffer * bits );
uint32_t	BitBufferGetPosition( BitBuffer * bits );
void	BitBufferByteAlign( BitBuffer * bits, int32_t addZeros );
void	BitBufferAdvance( BitBuffer * bits, uint32_t numBits );
void	BitBufferRewind( BitBuffer * bits, uint32_t numBits );
void	BitBufferWrite( BitBuffer * bits, uint32_t value, uint32_t numBits );
void	BitBufferReset( BitBuffer * bits);

/* number of unconsumed bits remaining in the buffer (latched at zero past end) */
static inline uint32_t BitBufferBitsRemaining( const BitBuffer * bits )
{
	uintptr_t bytesLeft;

	/* cur == end with bitIndex == 0 is a legitimate fully-consumed state;
	   overflow means cur passed end or bitIndex points inside a missing byte */
	if ( bits->cur > bits->end || ( bits->cur == bits->end && bits->bitIndex != 0 ) )
		return 0;

	bytesLeft = (uintptr_t)( bits->end - bits->cur );
	return (uint32_t)( bytesLeft * 8u - bits->bitIndex );
}

/* latched by a read/advance/rewind that ran past the buffer end */
static inline int BitBufferHasOverflow( const BitBuffer * bits )
{
	return ( bits->cur > bits->end ) || ( bits->cur == bits->end && bits->bitIndex != 0 );
}

/*
	Returns non-zero if at least numBits bits remain in the buffer.
	Cheaper than reading and checking the latched overflow flag.
*/
static inline int BitBufferCanRead( const BitBuffer * bits, uint32_t numBits )
{
	return BitBufferBitsRemaining( bits ) >= numBits;
}

#ifdef __cplusplus
}
#endif

#endif	/* __BITUTILITIES_H__ */
