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
    File:		ALACBitUtilities.c

	$NoKeywords: $
=============================================================================*/

#include <stdio.h>
#include "ALACBitUtilities.h"

#if defined(__GNUC__)
#define ALWAYS_INLINE_ATTR __attribute__((always_inline))
#else
#define ALWAYS_INLINE_ATTR
#endif

// BitBufferInit
//
void BitBufferInit( BitBuffer * bits, uint8_t * buffer, uint32_t byteSize )
{
	bits->cur		= buffer;
	bits->end		= bits->cur + byteSize;
	bits->bitIndex	= 0;
	bits->byteSize	= byteSize;
}

/*
	Shared tail path for the read routines. The caller has already established
	that fewer than three bytes are left, so every load is bounds-checked.
	Missing bytes are treated as zero and the overflow latch is set when the
	read consumes bits past the buffer end. windowBits is 24 for BitBufferRead
	and 16 for BitBufferReadSmall, matching the width of the original windows.
*/
static inline uint32_t ALWAYS_INLINE_ATTR
BitBufferReadTail( BitBuffer * bits, uint8_t numBits, uint8_t windowBits )
{
	uint32_t		bytesLeft = (uint32_t)( bits->end - bits->cur );
	uint32_t		window = 0;
	uint32_t		mask = ( windowBits == 24 ) ? 0x00FFFFFFu : 0x0000FFFFu;
	uint32_t		returnBits;
	uint32_t		newIndex;

	if ( windowBits == 24 )
	{
		if ( bytesLeft > 0 )
			window |= (uint32_t) bits->cur[0] << 16;
		if ( bytesLeft > 1 )
			window |= (uint32_t) bits->cur[1] << 8;
		if ( bytesLeft > 2 )
			window |= (uint32_t) bits->cur[2];
	}
	else
	{
		if ( bytesLeft > 0 )
			window |= (uint32_t) bits->cur[0] << 8;
		if ( bytesLeft > 1 )
			window |= (uint32_t) bits->cur[1];
	}

	returnBits = ( window << bits->bitIndex ) & mask;
	returnBits >>= ( windowBits - numBits );

	newIndex = bits->bitIndex + numBits;
	bits->cur	 += newIndex >> 3;
	bits->bitIndex = newIndex & 7;

	if ( bits->cur > bits->end || ( bits->cur == bits->end && bits->bitIndex != 0 ) )
	{
		// latch the overflow so subsequent reads stay inert
		bits->cur = bits->end + 1;
		bits->bitIndex = 0;
	}

	return returnBits;
}

// BitBufferRead
//
// Reads up to 16 bits. Never dereferences past the buffer end.
uint32_t BitBufferRead( BitBuffer * bits, uint8_t numBits )
{
	uint32_t		returnBits;

	// empty (fully consumed) or already latched past the end: nothing to read
	if ( bits->cur >= bits->end )
	{
		bits->cur = bits->end + 1;
		bits->bitIndex = 0;
		return 0;
	}

	if ( (uint32_t)( bits->end - bits->cur ) >= 3 )
	{
		// common case: the whole 24-bit window is inside the packet
		returnBits = ((uint32_t)bits->cur[0] << 16) | ((uint32_t)bits->cur[1] << 8) | ((uint32_t)bits->cur[2]);
		returnBits = returnBits << bits->bitIndex;
		returnBits &= 0x00FFFFFF;

		bits->bitIndex += numBits;

		returnBits = returnBits >> (24 - numBits);

		bits->cur		+= (bits->bitIndex >> 3);
		bits->bitIndex	&= 7;

		return returnBits;
	}

	return BitBufferReadTail( bits, numBits, 24 );
}

// BitBufferReadSmall
//
// Reads up to 8 bits
uint8_t BitBufferReadSmall( BitBuffer * bits, uint8_t numBits )
{
	uint16_t		returnBits;

	// empty (fully consumed) or already latched past the end: nothing to read
	if ( bits->cur >= bits->end )
	{
		bits->cur = bits->end + 1;
		bits->bitIndex = 0;
		return 0;
	}

	if ( (uint32_t)( bits->end - bits->cur ) >= 2 )
	{
		// common case: the whole 16-bit window is inside the packet
		returnBits = (uint16_t)( (bits->cur[0] << 8) | bits->cur[1] );
		returnBits = (uint16_t)( returnBits << bits->bitIndex );

		bits->bitIndex += numBits;

		returnBits = (uint16_t)( returnBits >> (16 - numBits) );

		bits->cur		+= (bits->bitIndex >> 3);
		bits->bitIndex	&= 7;

		return (uint8_t)returnBits;
	}

	return (uint8_t) BitBufferReadTail( bits, numBits, 16 );
}

// BitBufferReadOne
//
// Reads one bit
uint8_t BitBufferReadOne( BitBuffer * bits )
{
	uint8_t		returnBits;

	if ( bits->cur < bits->end )
	{
		returnBits = (uint8_t)( (bits->cur[0] >> (7 - bits->bitIndex)) & 1 );

		bits->bitIndex++;

		bits->cur		+= (bits->bitIndex >> 3);
		bits->bitIndex	&= 7;

		return returnBits;
	}

	// no bytes remain: latch overflow
	bits->cur = bits->end + 1;
	bits->bitIndex = 0;
	return 0;
}

// BitBufferPeek
//
uint32_t BitBufferPeek( BitBuffer * bits, uint8_t numBits )
{
	uint32_t		bytesLeft;
	uint32_t		window = 0;

	if ( bits->cur >= bits->end )
		return 0;

	bytesLeft = (uint32_t)( bits->end - bits->cur );

	if ( bytesLeft > 0 )
		window |= (uint32_t) bits->cur[0] << 16;
	if ( bytesLeft > 1 )
		window |= (uint32_t) bits->cur[1] << 8;
	if ( bytesLeft > 2 )
		window |= (uint32_t) bits->cur[2];

	return ( ( window << bits->bitIndex ) & 0x00FFFFFFu ) >> (24 - numBits);
}

// BitBufferPeekOne
//
uint32_t BitBufferPeekOne( BitBuffer * bits )
{
	if ( bits->cur >= bits->end )
		return 0;
	return ((bits->cur[0] >> (7 - bits->bitIndex)) & 1);
}

// BitBufferUnpackBERSize
//
uint32_t BitBufferUnpackBERSize( BitBuffer * bits )
{
	uint32_t		size;
	uint8_t		tmp;

	for ( size = 0, tmp = 0x80u; tmp &= 0x80u; size = (size << 7u) | (tmp & 0x7fu) )
		tmp = (uint8_t) BitBufferReadSmall( bits, 8 );

	return size;
}

// BitBufferGetPosition
//
uint32_t BitBufferGetPosition( BitBuffer * bits )
{
	uint8_t *		begin;

	begin = bits->end - bits->byteSize;

	return ((uint32_t)(bits->cur - begin) * 8) + bits->bitIndex;
}

// BitBufferByteAlign
//
void BitBufferByteAlign( BitBuffer * bits, int32_t addZeros )
{
	// align bit buffer to next byte boundary, writing zeros if requested
	if ( bits->bitIndex == 0 )
		return;

	if ( addZeros )
		BitBufferWrite( bits, 0, 8 - bits->bitIndex );
	else
		BitBufferAdvance( bits, 8 - bits->bitIndex );
}

// BitBufferAdvance
//
void BitBufferAdvance( BitBuffer * bits, uint32_t numBits )
{
	uint32_t		bytesLeft;
	uint64_t		bitsLeft;

	if ( numBits == 0 || BitBufferHasOverflow( bits ) )
		return;

	bytesLeft = (uint32_t)( bits->end - bits->cur );
	bitsLeft  = (uint64_t) bytesLeft * 8u - bits->bitIndex;

	if ( (uint64_t) numBits > bitsLeft )
	{
		// ran off the end: latch instead of wrapping the pointers
		bits->cur = bits->end + 1;
		bits->bitIndex = 0;
		return;
	}

	bits->bitIndex += numBits;
	bits->cur += (bits->bitIndex >> 3);
	bits->bitIndex &= 7;
}

// BitBufferRewind
//
void BitBufferRewind( BitBuffer * bits, uint32_t numBits )
{
	uint32_t	numBytes;

	if ( numBits == 0 )
		return;

	if ( BitBufferHasOverflow( bits ) )
	{
		// nothing sensible to rewind to after an overrun; reset to the start
		BitBufferReset( bits );
		return;
	}

	if ( bits->bitIndex >= numBits )
	{
		bits->bitIndex -= numBits;
		return;
	}

	numBits -= bits->bitIndex;
	bits->bitIndex = 0;

	numBytes	= numBits / 8;
	numBits		= numBits % 8;

	bits->cur -= numBytes;

	if ( numBits > 0 )
	{
		bits->bitIndex = 8 - numBits;
		bits->cur--;
	}

	if ( bits->cur < (bits->end - bits->byteSize) )
	{
		bits->cur		= (bits->end - bits->byteSize);
		bits->bitIndex	= 0;
	}
}

// BitBufferWrite
//
void BitBufferWrite( BitBuffer * bits, uint32_t bitValues, uint32_t numBits )
{
	uint32_t				invBitIndex;

	RequireAction( bits != nil, return; );
	RequireActionSilent( numBits > 0, return; );

	invBitIndex = 8 - bits->bitIndex;

	while ( numBits > 0 )
	{
		uint32_t		tmp;
		uint8_t		shift;
		uint8_t		mask;
		uint32_t		curNum;

		if ( bits->cur >= bits->end )
			return;

		curNum = MIN( invBitIndex, numBits );

		tmp = bitValues >> (numBits - curNum);

		shift  = (uint8_t)(invBitIndex - curNum);
		mask   = 0xffu >> (8 - curNum);		// must be done in two steps to avoid compiler sequencing ambiguity
		mask <<= shift;

		bits->cur[0] = (bits->cur[0] & ~mask) | (((uint8_t) tmp << shift)  & mask);
		numBits -= curNum;

		// increment to next byte if need be
		invBitIndex -= curNum;
		if ( invBitIndex == 0 )
		{
			invBitIndex = 8;
			bits->cur++;
		}
	}

	bits->bitIndex = 8 - invBitIndex;
}

void	BitBufferReset( BitBuffer * bits )
{
	bits->cur		= bits->end - bits->byteSize;
    bits->bitIndex	= 0;
}

#if PRAGMA_MARK
#pragma mark -
#endif
