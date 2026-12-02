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

/*
	File:		ALACEncoder.h
*/

#pragma once

#include <stdint.h>

#include "ALACAudioTypes.h"


struct BitBuffer;
class ALACElementScheduler;
struct ALACElementJob;

// Note: in C you can't typecast to a 2-dimensional array pointer but that's what we need when
// picking which coefs to use so we declare this typedef b/c we *can* typecast to this type
typedef int16_t (*SearchCoefs)[kALACMaxCoefs];

// Per-element encoding workspace.  The serial path binds this to the encoder's
// own persistent buffers/coef slots (so the original code path is unchanged);
// the parallel path binds it to an ALACElementJob's private storage and a
// snapshot of the element's coef/history state.  Every buffer here is fully
// overwritten by a single Encode*Core() call, so workspaces may be private to
// one element task.
struct ALACElementWorkspace
{
	int32_t *		mixBufferU;
	int32_t *		mixBufferV;
	int32_t *		predictorU;
	int32_t *		predictorV;
	uint16_t *		shiftBufferUV;
	uint8_t *		workBuffer;

	SearchCoefs		coefsU;			// points at a [kALACMaxSearches][kALACMaxCoefs] row block
	SearchCoefs		coefsV;
	int16_t *		lastMixRes;		// retained mixRes for this element's channel slot
};

class ALACEncoder
{
	friend struct ALACElementJob;

	public:
			ALACEncoder();
			virtual ~ALACEncoder();

			virtual int32_t	Encode(AudioFormatDescription theInputFormat, AudioFormatDescription theOutputFormat,
                                   unsigned char * theReadBuffer, unsigned char * theWriteBuffer, int32_t * ioNumBytes);
			virtual int32_t	Finish( );

			void				SetFastMode( bool fast ) { mFastMode = fast; };

			// this must be called *before* InitializeEncoder()
			void				SetFrameSize( uint32_t frameSize ) { mFrameSize = frameSize; };

			// Optional intra-packet parallel encoding of the independent
			// channel elements (SCE/CPE/LFE) of multichannel packets.
			//   0 (default) or 1 : the original serial encode path, byte for
			//                       byte identical to the single-threaded encoder.
			//   n >= 2           : element tasks are dispatched to a fixed pool
			//                       of n worker threads.  Packets are still
			//                       submitted serially by the caller; only the
			//                       elements within one packet run in parallel.
			// Should be called before Encode(); changing worker count while
			// encoding is in progress is not supported.
			void				SetParallelWorkers( uint32_t numWorkers ) { mParallelWorkers = numWorkers; };
			uint32_t			GetParallelWorkers() const { return mParallelWorkers; };

			// Install a custom element scheduler (e.g. the deterministic
			// scheduler used by the offline tests).  Non-owning: the caller
			// keeps the scheduler alive for the encoder's use.  When set, the
			// parallel job path is used even if SetParallelWorkers() was not
			// called; the built-in pool is not created.
			void				SetElementScheduler( ALACElementScheduler * scheduler ) { mElementScheduler = scheduler; };
			ALACElementScheduler *	GetElementScheduler() const { return mElementScheduler; };

			void				GetConfig( ALACSpecificConfig & config );
        uint32_t            GetMagicCookieSize(uint32_t inNumChannels);
        void				GetMagicCookie( void * config, uint32_t * ioSize );

        virtual int32_t	InitializeEncoder(AudioFormatDescription theOutputFormat);

    protected:
			virtual void		GetSourceFormat( const AudioFormatDescription * source, AudioFormatDescription * output );

			// Original serial entry points: keep their signatures and bind the
			// encoder's own member workspace before calling the shared cores.
			int32_t			EncodeStereo( struct BitBuffer * bitstream, void * input, uint32_t stride, uint32_t channelIndex, uint32_t numSamples );
			int32_t			EncodeStereoFast( struct BitBuffer * bitstream, void * input, uint32_t stride, uint32_t channelIndex, uint32_t numSamples );
			int32_t			EncodeStereoEscape( struct BitBuffer * bitstream, void * input, uint32_t stride, uint32_t numSamples, ALACElementWorkspace & ws );
			int32_t			EncodeMono( struct BitBuffer * bitstream, void * input, uint32_t stride, uint32_t channelIndex, uint32_t numSamples );

			// Workspace-parameterized element cores (the encoding algorithms).
			// The serial wrappers and the parallel ALACElementJob::Run() both
			// call these, so parallel output is bit-identical to serial.
			int32_t			EncodeStereoCore( struct BitBuffer * bitstream, void * input, uint32_t stride, uint32_t numSamples, ALACElementWorkspace & ws );
			int32_t			EncodeStereoFastCore( struct BitBuffer * bitstream, void * input, uint32_t stride, uint32_t numSamples, ALACElementWorkspace & ws );
			int32_t			EncodeMonoCore( struct BitBuffer * bitstream, void * input, uint32_t stride, uint32_t numSamples, ALACElementWorkspace & ws );

			// Build the layout-derived element jobs for one multichannel packet,
			// run them through the scheduler, splice the bit strings in canonical
			// order into packetBits and commit the per-element state only on
			// full success.
			int32_t			EncodeMultiChannelParallel( struct BitBuffer * packetBits, const AudioFormatDescription & theInputFormat,
			                                             unsigned char * theReadBuffer, uint32_t numFrames );

			// ALAC encoder parameters
			int16_t					mBitDepth;
			bool					mFastMode;

			// parallel element execution
			uint32_t				mParallelWorkers;	// 0/1 = serial legacy path
			ALACElementScheduler *	mElementScheduler;	// optional injected scheduler (non-owning)
			ALACElementScheduler *	mThreadPool;		// owned ALACThreadPoolScheduler, lazily created

			// encoding state
			int16_t					mLastMixRes[kALACMaxChannels];

			// encoding buffers
			int32_t *				mMixBufferU;
			int32_t *				mMixBufferV;
			int32_t *				mPredictorU;
			int32_t *				mPredictorV;
			uint16_t *				mShiftBufferUV;

			uint8_t *					mWorkBuffer;

			// per-channel coefficients buffers
			int16_t					mCoefsU[kALACMaxChannels][kALACMaxSearches][kALACMaxCoefs];
			int16_t					mCoefsV[kALACMaxChannels][kALACMaxSearches][kALACMaxCoefs];

			// encoding statistics
			uint32_t					mTotalBytesGenerated;
			uint32_t					mAvgBitRate;
			uint32_t					mMaxFrameBytes;
	        uint32_t                  mFrameSize;
	        uint32_t                  mMaxOutputBytes;
	        uint32_t                  mNumChannels;
	        uint32_t                  mOutputSampleRate;
};
