/*
	File:		ALACPullDecoder.cpp

	A pull-based ALAC decoder with a workspace that does not depend on the
	configured frame length.  A packet is parsed once to locate the residual
	streams of every element; each residual is then entropy-decoded lazily as
	the caller asks for successive frames.
*/

#include <string.h>

#include "ALACPullDecoder.h"

#include "ALACBitUtilities.h"
#include "EndianPortable.h"

#if defined(TARGET_RT_BIG_ENDIAN) && TARGET_RT_BIG_ENDIAN
	#define PULL_LBYTE	2
	#define PULL_MBYTE	1
	#define PULL_HBYTE	0
#else
	#define PULL_LBYTE	0
	#define PULL_MBYTE	1
	#define PULL_HBYTE	2
#endif

namespace
{

enum
{
	kQBSHIFT		= 9,
	kQB				= 1 << kQBSHIFT,
	kMMULSHIFT		= 2,
	kMDENSHIFT		= kQBSHIFT - kMMULSHIFT - 1,
	kMOFF			= 1 << (kMDENSHIFT - 2),
	kBITOFF			= 24,
	kMaxPrefix16	= 9,
	kMaxPrefix32	= 9,
	kMaxDataType16	= 16,
	kNumMeanClamp	= 0xffff
};

/*
	Bounds aware bit readers.  The caller of BeginPacket promises 16 readable
	zero bytes after the packet, but the structural parser should not depend
	on that promise either.
*/
uint32_t ReadByte( const uint8_t * in, uint32_t bytes, uint32_t index )
{
	return index < bytes ? in[index] : 0;
}

uint32_t Read32At( const uint8_t * in, uint32_t bytes, uint32_t index )
{
	return (ReadByte( in, bytes, index + 0 ) << 24) |
		   (ReadByte( in, bytes, index + 1 ) << 16) |
		   (ReadByte( in, bytes, index + 2 ) << 8)  |
		   (ReadByte( in, bytes, index + 3 ));
}

uint32_t PeekBits( const uint8_t * in, uint32_t bytes, uint32_t bitPos, uint32_t numBits )
{
	uint32_t bytePos = bitPos >> 3;
	uint32_t word = Read32At( in, bytes, bytePos );
	uint32_t shift = bitPos & 7;

	if ( shift + numBits <= 32 )
		return (word >> (32 - numBits - shift)) & (numBits == 32 ? 0xffffffffu : ((1u << numBits) - 1));

	{
		uint32_t high = word << shift;
		uint32_t low = ReadByte( in, bytes, bytePos + 4 );
		uint32_t extra = numBits - (32 - shift);
		uint32_t value = (high >> (32 - numBits)) | (low >> (8 - extra));

		if ( numBits >= 32 )
			return value;
		return value & ((1u << numBits) - 1);
	}
}

int32_t Lead32( uint32_t value )
{
	uint32_t mask = 1u << 31;
	int32_t bit;
	for ( bit = 0; bit < 32; bit++ )
	{
		if ( (mask & value) != 0 )
			break;
		mask >>= 1;
	}
	return bit;
}

int32_t LMul( uint32_t x )
{
	// matches lg3a(): floor(log2(x+3))
	return 31 - Lead32( x + 3 );
}

int32_t SignOf( int32_t value )
{
	int32_t negishift = ((uint32_t)-value) >> 31;
	return negishift | (value >> 31);
}

uint32_t GetStreamBits( const uint8_t * in, uint32_t bytes, uint32_t bitoffset, uint32_t numbits )
{
	uint32_t byteoffset = bitoffset >> 3;
	uint32_t load1 = Read32At( in, bytes, byteoffset );
	uint32_t result;

	if ( (numbits + (bitoffset & 7)) > 32 )
	{
		uint32_t load2 = ReadByte( in, bytes, byteoffset + 4 );
		uint32_t load2shift;

		result = load1 << (bitoffset & 7);
		load2shift = 8 - (numbits + (bitoffset & 7) - 32);
		load2 >>= load2shift;
		result >>= (32 - numbits);
		result |= load2;
	}
	else
	{
		result = load1 >> (32 - numbits - (bitoffset & 7));
	}

	if ( numbits != 32 )
		result &= ~(0xffffffffu << numbits);

	return result;
}

/*
	DynGet16 / DynGet32 are literal copies of the corresponding routines in
	ag_dec.c so the streaming decoder sees exactly the same symbol boundaries
	and values as dyn_decomp().
*/
uint32_t DynGet16( const uint8_t * in, uint32_t bytes, uint32_t * bitPos, uint32_t m, uint32_t k )
{
	uint32_t	tempbits = *bitPos;
	uint32_t	result = 0;
	uint32_t	pre = 0, v;
	uint32_t	streamlong;

	streamlong = Read32At( in, bytes, tempbits >> 3 );
	streamlong <<= (tempbits & 7);

	{
		uint32_t notI = ~streamlong;
		pre = (uint32_t)Lead32( notI );
	}

	if ( pre >= kMaxPrefix16 )
	{
		pre = kMaxPrefix16;
		tempbits += pre;
		streamlong <<= pre;
		result = streamlong >> (32 - kMaxDataType16);
		tempbits += kMaxDataType16;
	}
	else
	{
		tempbits += pre;
		tempbits += 1;
		streamlong <<= pre + 1;
		v = streamlong >> (32 - k);
		tempbits += k;

		result = pre * m + v - 1;

		if ( v < 2 )
		{
			result -= (v - 1);
			tempbits -= 1;
		}
	}

	*bitPos = tempbits;
	return result;
}

uint32_t DynGet32( const uint8_t * in, uint32_t bytes, uint32_t * bitPos, uint32_t m, uint32_t k, uint32_t maxbits )
{
	uint32_t	tempbits = *bitPos;
	uint32_t	v = 0;
	uint32_t	streamlong;
	uint32_t	result;

	streamlong = Read32At( in, bytes, tempbits >> 3 );
	streamlong <<= (tempbits & 7);

	{
		uint32_t notI = ~streamlong;
		result = (uint32_t)Lead32( notI );
	}

	if ( result >= kMaxPrefix32 )
	{
		result = GetStreamBits( in, bytes, tempbits + kMaxPrefix32, maxbits );
		tempbits += kMaxPrefix32 + maxbits;
	}
	else
	{
		tempbits += result;
		tempbits += 1;

		if ( k != 1 )
		{
			streamlong <<= result + 1;
			v = streamlong >> (32 - k);
			tempbits += k;
			tempbits -= 1;
			result = result * m;

			if ( v >= 2 )
			{
				result += (v - 1);
				tempbits += 1;
			}
		}
	}

	*bitPos = tempbits;
	return result;
}

} // namespace

ALACPullDecoder::ALACPullDecoder()
{
	memset( &mConfig, 0, sizeof(mConfig) );
	mInitialized	= false;
	mHasPacket		= false;
	mPacket			= 0;
	mPacketBytes	= 0;
	mPacketBits		= 0;
	mTotalFrames	= 0;
	mFramesRead		= 0;
	mElementCount	= 0;
	mSymbolCount	= 0;
}

ALACPullDecoder::~ALACPullDecoder()
{
}

int32_t ALACPullDecoder::Init( const void * inMagicCookie, uint32_t inMagicCookieSize )
{
	ALACSpecificConfig theConfig;

	mInitialized = false;
	ResetPacketState();
	mSymbolCount = 0;

	if ( inMagicCookie == 0 )
		return kALAC_ParamError;

	{
		const uint8_t *	cookie = (const uint8_t *)inMagicCookie;
		uint32_t		remaining = inMagicCookieSize;

		// Skip the optional 'frma' and 'alac' atom wrappers, exactly as the
		// stock decoder does, but only when they are complete.
		if ( remaining >= 8 && cookie[4] == 'f' && cookie[5] == 'r' && cookie[6] == 'm' && cookie[7] == 'a' )
		{
			if ( remaining < 12 )
				return kALAC_ParamError;
			cookie += 12;
			remaining -= 12;
		}
		if ( remaining >= 8 && cookie[4] == 'a' && cookie[5] == 'l' && cookie[6] == 'a' && cookie[7] == 'c' )
		{
			if ( remaining < 12 )
				return kALAC_ParamError;
			cookie += 12;
			remaining -= 12;
		}

		if ( remaining < sizeof(ALACSpecificConfig) )
			return kALAC_ParamError;

		memset( &theConfig, 0, sizeof(theConfig) );
		theConfig.frameLength			= Swap32BtoN( ((const ALACSpecificConfig *)cookie)->frameLength );
		theConfig.compatibleVersion		= ((const ALACSpecificConfig *)cookie)->compatibleVersion;
		theConfig.bitDepth				= ((const ALACSpecificConfig *)cookie)->bitDepth;
		theConfig.pb					= ((const ALACSpecificConfig *)cookie)->pb;
		theConfig.mb					= ((const ALACSpecificConfig *)cookie)->mb;
		theConfig.kb					= ((const ALACSpecificConfig *)cookie)->kb;
		theConfig.numChannels			= ((const ALACSpecificConfig *)cookie)->numChannels;
		theConfig.maxRun				= Swap16BtoN( ((const ALACSpecificConfig *)cookie)->maxRun );
		theConfig.maxFrameBytes			= Swap32BtoN( ((const ALACSpecificConfig *)cookie)->maxFrameBytes );
		theConfig.avgBitRate			= Swap32BtoN( ((const ALACSpecificConfig *)cookie)->avgBitRate );
		theConfig.sampleRate			= Swap32BtoN( ((const ALACSpecificConfig *)cookie)->sampleRate );
	}

	// Same compatibility rule as the stock decoder.
	if ( theConfig.compatibleVersion > kALACVersion )
		return kALAC_ParamError;
	if ( theConfig.bitDepth != 16 && theConfig.bitDepth != 24 )
		return kALAC_ParamError;
	if ( theConfig.numChannels < 1 || theConfig.numChannels > kMaxChannels )
		return kALAC_ParamError;
	if ( theConfig.frameLength < 1 || theConfig.frameLength > 65535 )
		return kALAC_ParamError;
	if ( theConfig.kb > 30 )
		return kALAC_ParamError;

	mConfig = theConfig;
	mInitialized = true;
	mSymbolCount = 0;
	return ALAC_noErr;
}

void ALACPullDecoder::ResetPacketState()
{
	mHasPacket		= false;
	mPacket			= 0;
	mPacketBytes	= 0;
	mPacketBits		= 0;
	mTotalFrames	= 0;
	mFramesRead		= 0;
	mElementCount	= 0;
}

void ALACPullDecoder::InitEntropy( EntropyState * state, uint32_t bitPos, uint32_t total,
								   uint32_t maxSize, uint32_t pbFactor )
{
	state->mBitPos			= bitPos;
	state->mTotal			= total;
	state->mDelivered		= 0;
	state->mPendingZeros	= 0;
	state->mMaxSize			= maxSize;
	state->mMb				= mConfig.mb;
	state->mPb				= (mConfig.pb * pbFactor) / 4;
	state->mKb				= mConfig.kb;
	state->mWb				= (1u << mConfig.kb) - 1;
	state->mZmode			= 0;
	state->mValid			= true;
}

/*
	ScanResidual()
	- the single locating pass over one residual stream.  It walks the same
	  symbol sequence dyn_decomp() would, without retaining any samples, and
	  reports the bit position just past the stream.
*/
int32_t ALACPullDecoder::ScanResidual( uint32_t startBit, uint32_t numSamples,
									   uint32_t maxSize, uint32_t pbFactor, uint32_t * outEndBit )
{
	uint32_t	bitPos = startBit;
	uint32_t	produced = 0;
	uint32_t	mb, pb, kb, wb;
	int32_t		zmode = 0;
	uint32_t	maxPos = mPacketBytes * 8;

	pb = (mConfig.pb * pbFactor) / 4;
	mb = mConfig.mb;
	kb = mConfig.kb;
	wb = (1u << kb) - 1;

	while ( produced < numSamples )
	{
		uint32_t n;

		if ( bitPos >= maxPos )
			return kALAC_ParamError;

		{
			uint32_t m = mb >> kQBSHIFT;
			uint32_t k = (uint32_t)LMul( m );
			if ( k > kb )
				k = kb;
			m = (1u << k) - 1;

			n = DynGet32( mPacket, mPacketBytes, &bitPos, m, k, maxSize );
			mSymbolCount++;
		}

		produced++;

		mb = pb * (n + (uint32_t)zmode) + mb - ((pb * mb) >> kQBSHIFT);
		if ( n > kNumMeanClamp )
			mb = kNumMeanClamp;

		zmode = 0;

		if ( ((mb << kMMULSHIFT) < kQB) && (produced < numSamples) )
		{
			uint32_t k, mz, zeros;

			zmode = 1;
			k = (uint32_t)Lead32( mb ) - kBITOFF + ((mb + kMOFF) >> kMDENSHIFT);
			mz = ((1u << k) - 1) & wb;

			zeros = DynGet16( mPacket, mPacketBytes, &bitPos, mz, k );
			mSymbolCount++;

			if ( produced + zeros > numSamples )
				return kALAC_ParamError;

			produced += zeros;

			if ( zeros >= 65535 )
				zmode = 0;

			mb = 0;
		}
	}

	// The stock decoder advances the bit buffer and then checks that its
	// byte pointer has not passed the end of the buffer.
	if ( (bitPos >> 3) > mPacketBytes )
		return kALAC_ParamError;

	*outEndBit = bitPos;
	return ALAC_noErr;
}

int32_t ALACPullDecoder::ParsePacket()
{
	uint32_t	cursor = 0;
	uint32_t	channelsSeen = 0;
	uint32_t	frames = 0;
	bool		haveFrames = false;
	uint32_t	elementCount = 0;

	while ( true )
	{
		uint32_t tag;

		if ( cursor + 3 > mPacketBits )
			return kALAC_ParamError;
		tag = PeekBits( mPacket, mPacketBytes, cursor, 3 );
		cursor += 3;

		if ( tag == ID_END )
		{
			// Byte align; trailing bits in the last byte are ignored.
			cursor = (cursor + 7) & ~7u;
			if ( cursor > mPacketBits )
				return kALAC_ParamError;
			if ( channelsSeen != (uint32_t)mConfig.numChannels )
				return kALAC_ParamError;
			if ( elementCount == 0 || !haveFrames )
				return kALAC_ParamError;
			mTotalFrames = frames;
			mFramesRead = 0;
			mElementCount = elementCount;
			return ALAC_noErr;
		}

		if ( tag != ID_SCE && tag != ID_CPE && tag != ID_LFE )
			return kALAC_ParamError;

		if ( elementCount >= (uint32_t)kMaxElements )
			return kALAC_ParamError;

		{
			ElementState &	element = mElements[elementCount];
			uint32_t		elementChannels = (tag == ID_CPE) ? 2 : 1;
			uint32_t		elementInstanceTag;
			uint32_t		unusedHeader;
			uint32_t		headerByte;
			uint32_t		partialFrame;
			uint32_t		bytesShifted;
			uint32_t		escapeFlag;
			uint32_t		numSamples;
			uint32_t		chanBits;

			if ( channelsSeen + elementChannels > (uint32_t)mConfig.numChannels )
				return kALAC_ParamError;

			if ( cursor + 16 > mPacketBits )
				return kALAC_ParamError;
			elementInstanceTag = PeekBits( mPacket, mPacketBytes, cursor, 4 );
			(void)elementInstanceTag;
			cursor += 4;
			unusedHeader = PeekBits( mPacket, mPacketBytes, cursor, 12 );
			cursor += 12;
			if ( unusedHeader != 0 )
				return kALAC_ParamError;

			if ( cursor + 4 > mPacketBits )
				return kALAC_ParamError;
			headerByte = PeekBits( mPacket, mPacketBytes, cursor, 4 );
			cursor += 4;

			partialFrame = (headerByte >> 3) & 1;
			bytesShifted = (headerByte >> 1) & 3;
			escapeFlag = headerByte & 1;

			if ( bytesShifted == 3 )
				return kALAC_ParamError;

			numSamples = mConfig.frameLength;
			if ( partialFrame != 0 )
			{
				if ( cursor + 32 > mPacketBits )
					return kALAC_ParamError;
				numSamples = 0;
				for ( uint32_t piece = 0; piece < 2; piece++ )
				{
					numSamples = (numSamples << 16) | PeekBits( mPacket, mPacketBytes, cursor, 16 );
					cursor += 16;
				}
				// A partial frame cannot exceed the configured frame length.
				if ( numSamples == 0 || numSamples > mConfig.frameLength )
					return kALAC_ParamError;
			}

			if ( haveFrames && numSamples != frames )
				return kALAC_ParamError;
			frames = numSamples;
			haveFrames = true;

			element.mTag			= (uint8_t)tag;
			element.mChannels		= (uint8_t)elementChannels;
			element.mEscape			= (uint8_t)escapeFlag;
			element.mBaseChannel	= (uint8_t)channelsSeen;
			element.mBytesShifted	= 0;
			element.mMixBits		= 0;
			element.mMixRes			= 0;
			element.mShiftStart		= 0;
			element.mShiftBitsPerValue = 0;
			element.mEscapeStart	= 0;

			if ( escapeFlag != 0 )
			{
				// Escape samples are stored at full bit depth, interleaved
				// between the channels of the element.
				uint64_t dataBits = (uint64_t)numSamples * elementChannels * mConfig.bitDepth;

				if ( cursor + dataBits > (uint64_t)mPacketBits )
					return kALAC_ParamError;

				element.mEscapeStart = cursor;
				cursor += (uint32_t)dataBits;
			}
			else
			{
				uint32_t mixBits;
				int32_t  mixRes;
				uint32_t mode[2], denShift[2], pbFactor[2], numActive[2];
				int16_t  coefs[2][kMaxCoefs];
				uint32_t shift;
				uint32_t shiftStart = 0;

				if ( cursor + 16 > mPacketBits )
					return kALAC_ParamError;
				mixBits = PeekBits( mPacket, mPacketBytes, cursor, 8 );
				cursor += 8;
				mixRes = (int8_t)(PeekBits( mPacket, mPacketBytes, cursor, 8 ) & 0xff);
				cursor += 8;

				for ( uint32_t c = 0; c < elementChannels; c++ )
				{
					uint32_t hb;

					if ( cursor + 16 > mPacketBits )
						return kALAC_ParamError;
					hb = PeekBits( mPacket, mPacketBytes, cursor, 8 );
					cursor += 8;
					mode[c] = hb >> 4;
					denShift[c] = hb & 0xf;

					hb = PeekBits( mPacket, mPacketBytes, cursor, 8 );
					cursor += 8;
					pbFactor[c] = hb >> 5;
					numActive[c] = hb & 0x1f;

					if ( denShift[c] == 0 )
						return kALAC_ParamError;
					if ( cursor + numActive[c] * 16 > mPacketBits )
						return kALAC_ParamError;
					for ( uint32_t i = 0; i < numActive[c]; i++ )
					{
						if ( i >= (uint32_t)kMaxCoefs )
							return kALAC_ParamError;
						coefs[c][i] = (int16_t)PeekBits( mPacket, mPacketBytes, cursor, 16 );
						cursor += 16;
					}
				}

				shift = bytesShifted * 8;
				chanBits = mConfig.bitDepth - shift + (elementChannels == 2 ? 1 : 0);

				if ( bytesShifted != 0 )
				{
					uint64_t shiftBits = (uint64_t)shift * numSamples * elementChannels;

					if ( cursor + shiftBits > (uint64_t)mPacketBits )
						return kALAC_ParamError;
					shiftStart = cursor;
					cursor += (uint32_t)shiftBits;
				}

				element.mMixBits = (uint8_t)mixBits;
				element.mMixRes = (int8_t)mixRes;
				element.mBytesShifted = (uint8_t)bytesShifted;
				element.mShiftStart = shiftStart;
				element.mShiftBitsPerValue = shift;

				for ( uint32_t c = 0; c < elementChannels; c++ )
				{
					uint32_t channel = channelsSeen + c;
					uint32_t residualStart = cursor;
					uint32_t residualEnd = 0;
					int32_t  status;

					status = ScanResidual( residualStart, numSamples, chanBits, pbFactor[c], &residualEnd );
					if ( status != ALAC_noErr )
						return status;
					cursor = residualEnd;

					InitEntropy( &mEntropy[channel], residualStart, numSamples, chanBits, pbFactor[c] );

					memset( &mStage1[channel], 0, sizeof(PredictorState) );
					memset( &mStage2[channel], 0, sizeof(PredictorState) );
					mStage1[channel].mNumActive = 31;
					mStage1[channel].mDenShift = 0;
					mStage1[channel].mChanBits = chanBits;
					mStage1[channel].mMode = mode[c];
					mStage1[channel].mValid = true;
					mStage2[channel].mNumActive = numActive[c];
					mStage2[channel].mDenShift = denShift[c];
					mStage2[channel].mChanBits = chanBits;
					mStage2[channel].mMode = mode[c];
					mStage2[channel].mValid = true;
					for ( uint32_t i = 0; i < numActive[c]; i++ )
						mStage2[channel].mCoefs[i] = coefs[c][i];
				}
			}

			channelsSeen += elementChannels;
			elementCount++;
		}
	}
}

int32_t ALACPullDecoder::BeginPacket( const uint8_t * packet, uint32_t packetBytes, uint32_t * outTotalFrames )
{
	int32_t status;

	if ( outTotalFrames != 0 )
		*outTotalFrames = 0;

	ResetPacketState();
	mSymbolCount = 0;

	if ( outTotalFrames == 0 )
		return kALAC_ParamError;
	if ( !mInitialized )
		return kALAC_ParamError;
	if ( packet == 0 || packetBytes == 0 )
		return kALAC_ParamError;

	mPacket			= packet;
	mPacketBytes	= packetBytes;
	mPacketBits		= packetBytes * 8;

	status = ParsePacket();
	if ( status != ALAC_noErr )
	{
		ResetPacketState();
		mSymbolCount = 0;
		return status;
	}

	mHasPacket = true;
	mFramesRead = 0;
	*outTotalFrames = mTotalFrames;
	return ALAC_noErr;
}

int32_t ALACPullDecoder::DecodeNextResidual( EntropyState * state, int32_t * outValue )
{
	uint32_t n, ndecode;
	int32_t  multiplier;

	if ( state->mDelivered >= state->mTotal )
		return kALAC_ParamError;

	if ( state->mPendingZeros != 0 )
	{
		state->mPendingZeros--;
		state->mDelivered++;
		*outValue = 0;
		return ALAC_noErr;
	}

	if ( state->mBitPos >= mPacketBytes * 8 )
		return kALAC_ParamError;

	{
		uint32_t m = state->mMb >> kQBSHIFT;
		uint32_t k = (uint32_t)LMul( m );
		if ( k > state->mKb )
			k = state->mKb;
		m = (1u << k) - 1;

		n = DynGet32( mPacket, mPacketBytes, &state->mBitPos, m, k, state->mMaxSize );
		mSymbolCount++;
	}

	ndecode = n + (uint32_t)state->mZmode;
	multiplier = -((int32_t)(ndecode & 1));
	multiplier |= 1;
	*outValue = (int32_t)((ndecode + 1) >> 1) * multiplier;

	state->mDelivered++;

	state->mMb = state->mPb * (n + (uint32_t)state->mZmode) + state->mMb -
				 ((state->mPb * state->mMb) >> kQBSHIFT);
	if ( n > kNumMeanClamp )
		state->mMb = kNumMeanClamp;

	state->mZmode = 0;

	if ( ((state->mMb << kMMULSHIFT) < kQB) && (state->mDelivered < state->mTotal) )
	{
		uint32_t k, mz, zeros;

		state->mZmode = 1;
		k = (uint32_t)Lead32( state->mMb ) - kBITOFF + ((state->mMb + kMOFF) >> kMDENSHIFT);
		mz = ((1u << k) - 1) & state->mWb;

		zeros = DynGet16( mPacket, mPacketBytes, &state->mBitPos, mz, k );
		mSymbolCount++;

		if ( state->mDelivered + zeros > state->mTotal )
			return kALAC_ParamError;

		state->mPendingZeros = zeros;

		if ( zeros >= 65535 )
			state->mZmode = 0;

		state->mMb = 0;
	}

	return ALAC_noErr;
}

/*
	PredictSample()
	- one step of unpc_block().  It is kept sample-by-sample so a read of
	  any size can continue exactly where the previous one stopped.
*/
int32_t ALACPullDecoder::PredictSample( PredictorState * state, int32_t residual, int32_t * outValue )
{
	uint32_t	pos = state->mFramePos;
	uint32_t	chanshift = 32 - state->mChanBits;
	int32_t		out;

	if ( pos == 0 || state->mNumActive == 0 )
	{
		out = residual;
	}
	else if ( state->mNumActive == 31 )
	{
		int32_t del = residual + state->mHist[(pos - 1) & (kHistorySize - 1)];
		out = (del << chanshift) >> chanshift;
	}
	else if ( pos <= state->mNumActive )
	{
		int32_t del = residual + state->mHist[(pos - 1) & (kHistorySize - 1)];
		out = (del << chanshift) >> chanshift;
	}
	else
	{
		uint32_t	limit = state->mNumActive + 1;
		int32_t		top = state->mHist[(pos - limit) & (kHistorySize - 1)];
		int32_t		sum = 0;
		int32_t		denhalf = 1 << (state->mDenShift - 1);
		int32_t		del0 = residual;
		int32_t		sg = SignOf( residual );
		int32_t		del;
		int32_t		k;

		for ( k = 0; k < (int32_t)state->mNumActive; k++ )
		{
			int32_t previous = state->mHist[(pos - 1 - k) & (kHistorySize - 1)];
			sum += (int32_t)state->mCoefs[k] * (previous - top);
		}

		del = residual + top + ((sum + denhalf) >> state->mDenShift);
		out = (del << chanshift) >> chanshift;

		if ( sg > 0 )
		{
			for ( k = (int32_t)state->mNumActive - 1; k >= 0; k-- )
			{
				int32_t dd = top - state->mHist[(pos - 1 - k) & (kHistorySize - 1)];
				int32_t sgn = SignOf( dd );
				state->mCoefs[k] -= (int16_t)sgn;
				del0 -= (int32_t)(state->mNumActive - k) * ((sgn * dd) >> state->mDenShift);
				if ( del0 <= 0 )
					break;
			}
		}
		else if ( sg < 0 )
		{
			for ( k = (int32_t)state->mNumActive - 1; k >= 0; k-- )
			{
				int32_t dd = top - state->mHist[(pos - 1 - k) & (kHistorySize - 1)];
				int32_t sgn = SignOf( dd );
				state->mCoefs[k] += (int16_t)sgn;
				del0 -= (int32_t)(state->mNumActive - k) * (((-sgn) * dd) >> state->mDenShift);
				if ( del0 >= 0 )
					break;
			}
		}
	}

	state->mHist[pos & (kHistorySize - 1)] = out;
	state->mFramePos = pos + 1;
	*outValue = out;
	return ALAC_noErr;
}

void ALACPullDecoder::StoreSample( uint8_t * out, int32_t value ) const
{
	if ( mConfig.bitDepth == 16 )
	{
		int16_t sample = (int16_t)value;
		memcpy( out, &sample, sizeof(sample) );
	}
	else
	{
		out[PULL_LBYTE] = (uint8_t)((uint32_t)value & 0xff);
		out[PULL_MBYTE] = (uint8_t)(((uint32_t)value >> 8) & 0xff);
		out[PULL_HBYTE] = (uint8_t)(((uint32_t)value >> 16) & 0xff);
	}
}

int32_t ALACPullDecoder::ReadRawEscape( const ElementState & element, uint32_t frame,
										uint32_t channel, int32_t * outValue ) const
{
	uint64_t	bitPos = (uint64_t)element.mEscapeStart +
					   (uint64_t)(frame * element.mChannels + channel) * mConfig.bitDepth;
	uint32_t	value;

	if ( bitPos + mConfig.bitDepth > (uint64_t)mPacketBits )
		return kALAC_ParamError;

	value = GetStreamBits( mPacket, mPacketBytes, (uint32_t)bitPos, mConfig.bitDepth );
	if ( mConfig.bitDepth == 16 )
		*outValue = (int16_t)value;
	else
		*outValue = (int32_t)(value << 8) >> 8;
	return ALAC_noErr;
}

int32_t ALACPullDecoder::ReadShiftValue( const ElementState & element, uint32_t frame,
										 uint32_t channel, uint32_t * outValue ) const
{
	uint64_t bitPos = (uint64_t)element.mShiftStart +
					  (uint64_t)(frame * element.mChannels + channel) * element.mShiftBitsPerValue;

	if ( bitPos + element.mShiftBitsPerValue > (uint64_t)mPacketBits )
		return kALAC_ParamError;

	*outValue = GetStreamBits( mPacket, mPacketBytes, (uint32_t)bitPos, element.mShiftBitsPerValue );
	return ALAC_noErr;
}

int32_t ALACPullDecoder::ReadFrames( uint8_t * pcm, uint32_t capacityFrames, uint32_t * outReadFrames )
{
	uint32_t	remaining;
	uint32_t	count;
	uint32_t	bytesPerSample;
	uint32_t	i;

	if ( outReadFrames == 0 )
		return kALAC_ParamError;
	*outReadFrames = 0;

	if ( !mHasPacket )
		return kALAC_ParamError;

	if ( capacityFrames == 0 )
		return ALAC_noErr;	// a null pcm is permitted in this case

	if ( pcm == 0 )
		return kALAC_ParamError;

	remaining = mTotalFrames - mFramesRead;
	count = capacityFrames < remaining ? capacityFrames : remaining;
	if ( count == 0 )
		return ALAC_noErr;

	bytesPerSample = mConfig.bitDepth / 8;

	for ( i = 0; i < count; i++ )
	{
		uint32_t frame = mFramesRead + i;

		for ( uint32_t e = 0; e < mElementCount; e++ )
		{
			const ElementState & element = mElements[e];
			uint8_t *	outLeft;
			int32_t		u = 0;
			int32_t		v = 0;
			uint32_t	uShift = 0;
			uint32_t	vShift = 0;
			int32_t		status;

			if ( element.mEscape != 0 )
			{
				status = ReadRawEscape( element, frame, 0, &u );
				if ( status != ALAC_noErr )
					return status;
				if ( element.mChannels == 2 )
				{
					status = ReadRawEscape( element, frame, 1, &v );
					if ( status != ALAC_noErr )
						return status;
				}
			}
			else
			{
				for ( uint32_t c = 0; c < element.mChannels; c++ )
				{
					uint32_t channel = element.mBaseChannel + c;
					int32_t residual = 0;
					int32_t predicted = 0;

					status = DecodeNextResidual( &mEntropy[channel], &residual );
					if ( status != ALAC_noErr )
						return status;

					if ( mStage1[channel].mMode != 0 )
					{
						status = PredictSample( &mStage1[channel], residual, &predicted );
						if ( status != ALAC_noErr )
							return status;
						residual = predicted;
					}

					status = PredictSample( &mStage2[channel], residual, &predicted );
					if ( status != ALAC_noErr )
						return status;

					if ( c == 0 )
						u = predicted;
					else
						v = predicted;
				}

				if ( element.mBytesShifted != 0 )
				{
					status = ReadShiftValue( element, frame, 0, &uShift );
					if ( status != ALAC_noErr )
						return status;
					if ( element.mChannels == 2 )
					{
						status = ReadShiftValue( element, frame, 1, &vShift );
						if ( status != ALAC_noErr )
							return status;
					}
				}
			}

			outLeft = pcm + ((size_t)i * mConfig.numChannels + element.mBaseChannel) * bytesPerSample;

			if ( element.mChannels == 2 )
			{
				int32_t left, right;

				if ( element.mMixRes != 0 )
				{
					left = u + v - ((element.mMixRes * v) >> element.mMixBits);
					right = left - v;
				}
				else
				{
					left = u;
					right = v;
				}

				if ( mConfig.bitDepth == 24 && element.mBytesShifted != 0 )
				{
					uint32_t shift = element.mBytesShifted * 8;
					left = (int32_t)(((uint32_t)left << shift) | uShift);
					right = (int32_t)(((uint32_t)right << shift) | vShift);
				}

				StoreSample( outLeft, left );
				StoreSample( outLeft + bytesPerSample, right );
			}
			else
			{
				int32_t value = u;

				if ( mConfig.bitDepth == 24 && element.mBytesShifted != 0 )
				{
					uint32_t shift = element.mBytesShifted * 8;
					value = (int32_t)(((uint32_t)value << shift) | uShift);
				}

				StoreSample( outLeft, value );
			}
		}
	}

	mFramesRead += count;
	*outReadFrames = count;
	return ALAC_noErr;
}
