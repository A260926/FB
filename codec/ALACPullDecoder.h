/*
	File:		ALACPullDecoder.h

	A pull-based ALAC decoder.  The caller lends one complete compressed
	packet at a time and then pulls PCM in pieces of any size.  All mutable
	state lives in the object and does not grow with the configured frame
	length, so a packet of up to 65535 frames can be played through a fixed
	workspace.
*/

#ifndef _ALACPULLDECODER_H
#define _ALACPULLDECODER_H

#if PRAGMA_ONCE
#pragma once
#endif

#include <stdint.h>

#include "ALACAudioTypes.h"

class ALACPullDecoder
{
	public:
		ALACPullDecoder();
		~ALACPullDecoder();

		// Init() accepts the same magic cookie as ALACDecoder and validates it
		// for the configurations supported here: 16 or 24 bits per sample,
		// 1..8 channels and a frame length of 1..65535.
		//
		// BeginPacket() borrows the caller's complete packet.  The caller must
		// guarantee 16 readable zero bytes immediately after the packet (they
		// are not included in packetBytes).  The packet contents must stay
		// valid until the next BeginPacket(), Init() or destruction.
		//
		// ReadFrames() writes at most capacityFrames frames, interleaved in
		// element order using the same packing and native byte order as
		// ALACDecoder::Decode().  A zero capacity does not advance and may be
		// passed with a null pcm.  Reading past the end returns zero frames.
		//
		// All three return 0 on success and kALAC_ParamError for invalid
		// arguments or state.
		int32_t	Init( const void * inMagicCookie, uint32_t inMagicCookieSize );
		int32_t	BeginPacket( const uint8_t * packet, uint32_t packetBytes, uint32_t * outTotalFrames );
		int32_t	ReadFrames( uint8_t * pcm, uint32_t capacityFrames, uint32_t * outReadFrames );

		// Diagnostic counter: number of entropy symbols consumed since the
		// last BeginPacket().  Locating a packet costs one pass over each
		// residual; reading it costs one more.  The counter therefore stops
		// growing once the packet has been fully read, regardless of how the
		// reads were sliced.
		uint64_t	EntropySymbolCount() const { return mSymbolCount; }

	private:
		enum
		{
			kMaxChannels	= 8,
			kMaxElements	= 8,
			kHistorySize	= 32,
			kMaxCoefs		= 32
		};

		// One adaptive-Golomb residual stream.  The fields mirror the local
		// variables of dyn_decomp() so a stream can be decoded a few samples
		// at a time without restarting it.
		struct EntropyState
		{
			uint32_t	mBitPos;			// absolute bit offset in the packet
			uint32_t	mTotal;				// samples in this stream
			uint32_t	mDelivered;			// samples handed to the predictor
			uint32_t	mPendingZeros;		// decoded zero-run samples not yet handed over
			uint32_t	mMaxSize;			// chanBits used by dyn_get_32bit()
			uint32_t	mMb;
			uint32_t	mPb;
			uint32_t	mKb;
			uint32_t	mWb;
			int32_t		mZmode;
			bool		mValid;
		};

		// One instance of the dynamic predictor.  mHist holds a power-of-two
		// ring of previous outputs; slot (mFramePos - 1) always holds the most
		// recent output, which is all a predictor with at most 31 taps needs.
		struct PredictorState
		{
			int32_t		mHist[kHistorySize];
			int16_t		mCoefs[kMaxCoefs];
			uint32_t	mFramePos;
			uint32_t	mNumActive;
			uint32_t	mDenShift;
			uint32_t	mChanBits;
			uint32_t	mMode;
			bool		mValid;
		};

		struct ElementState
		{
			uint8_t		mTag;
			uint8_t		mChannels;
			uint8_t		mEscape;
			uint8_t		mBytesShifted;
			uint8_t		mBaseChannel;
			uint8_t		mMixBits;
			int8_t		mMixRes;
			uint32_t	mShiftStart;			// absolute bit offset of shift bytes
			uint32_t	mShiftBitsPerValue;
			uint32_t	mEscapeStart;			// absolute bit offset of raw samples
		};

		void		ResetPacketState();
		int32_t		ParsePacket();
		void		InitEntropy( EntropyState * state, uint32_t bitPos, uint32_t total,
								uint32_t maxSize, uint32_t pbFactor );
		int32_t		ScanResidual( uint32_t startBit, uint32_t numSamples, uint32_t maxSize,
								  uint32_t pbFactor, uint32_t * outEndBit );
		int32_t		DecodeNextResidual( EntropyState * state, int32_t * outValue );
		int32_t		PredictSample( PredictorState * state, int32_t residual, int32_t * outValue );
		int32_t		ReadRawEscape( const ElementState & element, uint32_t frame,
								   uint32_t channel, int32_t * outValue ) const;
		int32_t		ReadShiftValue( const ElementState & element, uint32_t frame,
									uint32_t channel, uint32_t * outValue ) const;
		void		StoreSample( uint8_t * out, int32_t value ) const;

		ALACSpecificConfig	mConfig;

		bool				mInitialized;
		bool				mHasPacket;

		const uint8_t *		mPacket;
		uint32_t			mPacketBytes;
		uint32_t			mPacketBits;
		uint32_t			mTotalFrames;
		uint32_t			mFramesRead;

		uint32_t			mElementCount;
		ElementState		mElements[kMaxElements];

		EntropyState		mEntropy[kMaxChannels];
		PredictorState		mStage1[kMaxChannels];
		PredictorState		mStage2[kMaxChannels];

		uint64_t			mSymbolCount;
};

#endif	/* _ALACPULLDECODER_H */
