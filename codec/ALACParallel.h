/*
 * Copyright (c) 2026 Apple Inc. All rights reserved.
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
 */

/*
	File:		ALACParallel.h

	Contains:	Intra-packet parallel element encoding for ALACEncoder.

	The encoder turns the channel elements selected by the channel layout map
	(SCE / CPE / LFE) into ALACElementJob objects, one per element, and hands
	the ordered array to an ALACElementScheduler.  Each job owns its temporary
	sample buffers, its private bit output and a snapshot of the per-channel
	predictor/coef state, so jobs never share mutable workspace.  The scheduler
	may run the jobs on a fixed thread pool or in any order (the offline tests
	use a scripted scheduler to control completion order and inject failures).

	The encoder only commits the snapshot state, statistics and the visible
	output after every job (and the canonical-order bit assembly) has succeeded.
*/

#ifndef __ALACPARALLEL_H
#define __ALACPARALLEL_H

#include <stdint.h>

#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "ALACAudioTypes.h"
#include "ALACBitUtilities.h"

#ifdef __cplusplus

class ALACEncoder;

// One channel element (SCE / CPE / LFE) of a single packet.
//
// The jobs array handed to a scheduler is always in canonical channel-element
// order (the same order the serial Encode() loop walks the layout map).  A
// scheduler is free to execute the jobs in any order and on any threads; the
// encoder reassembles the bit strings in array order afterwards.
struct ALACElementJob
{
	// ---- identity (set by the encoder) ----
	uint8_t						elementTag;		// ID_SCE / ID_CPE / ID_LFE
	uint8_t						instanceTag;	// 4-bit element instance tag
	uint32_t					channelIndex;	// first interleaved channel / coef slot
	uint32_t					numSamples;		// frames in this packet (<= mFrameSize)
	uint32_t					stride;			// input interleaving stride (channels/frame)
	uint8_t *					input;			// read-only source samples for this element
	ALACEncoder *				encoder;		// encoder that owns the packet

	// ---- task-private bit output ----
	// Contains the 7-bit element prefix (tag + instance tag) followed by the
	// element body, packed MSB-first from bit 0.  bitLength is the number of
	// valid bits; the final byte may be partially filled.
	std::vector<uint8_t>		bitStorage;
	uint32_t					bitLength;

	// ---- task-private scratch buffers (sized for mFrameSize frames) ----
	std::vector<int32_t>		mixBufferU;
	std::vector<int32_t>		mixBufferV;
	std::vector<int32_t>		predictorU;
	std::vector<int32_t>		predictorV;
	std::vector<uint16_t>		shiftBufferUV;
	std::vector<uint8_t>		workBuffer;

	// ---- private copy of the persistent per-channel prediction state ----
	// Flat [kALACMaxSearches][kALACMaxCoefs] coef rows for this element's
	// channel slot, plus the retained mixRes for CPE slots.  The real encoder
	// state is only updated from these after the whole packet succeeds.
	int16_t						coefsU[kALACMaxSearches * kALACMaxCoefs];
	int16_t						coefsV[kALACMaxSearches * kALACMaxCoefs];
	int16_t						lastMixRes;

	// ---- result / test seam ----
	int32_t						status;			// ALAC_noErr or a negative error
	uint32_t					faultStatus;	// non-zero: Run() returns it immediately (test injection)

	ALACElementJob()
		: elementTag( 0 ), instanceTag( 0 ), channelIndex( 0 ),
		  numSamples( 0 ), stride( 0 ), input( nullptr ), encoder( nullptr ),
		  bitLength( 0 ), lastMixRes( 0 ), status( ALAC_noErr ), faultStatus( 0 )
	{
		for ( uint32_t i = 0; i < ( sizeof( coefsU ) / sizeof( coefsU[0] ) ); i++ )
			coefsU[i] = 0;
		for ( uint32_t i = 0; i < ( sizeof( coefsV ) / sizeof( coefsV[0] ) ); i++ )
			coefsV[i] = 0;
	}

	// Encode this element with its private workspace/state.  Safe to call from
	// any thread.  Returns ALAC_noErr on success; on failure status is set.
	int32_t						Run();
};

// Scheduler abstraction for the element jobs of one packet.
//
// RunAll() must execute every job and block until all of them have finished.
// It returns ALAC_noErr only if every job succeeded; otherwise it returns the
// first error observed.  Implementations may run jobs inline, on a pool or
// under scripted ordering (the offline tests do the latter).
class ALACElementScheduler
{
	public:
		virtual						~ALACElementScheduler() {}

		virtual int32_t				RunAll( ALACElementJob * jobs, uint32_t numJobs ) = 0;
};

// Fixed-size worker pool scheduler used by ALACEncoder when parallel mode is
// enabled with SetParallelWorkers(n) (n >= 2).  The pool threads persist across
// packets; an Encode() call submits one batch and waits inside RunAll(), so a
// given encoder never has two packets in flight at once.  The pool has no
// encoder-owned state: jobs carry their own workspace, so one pool may also be
// shared by several independent encoders.
class ALACThreadPoolScheduler : public ALACElementScheduler
{
	public:
		explicit					ALACThreadPoolScheduler( uint32_t numWorkers );
		virtual						~ALACThreadPoolScheduler();

		virtual int32_t				RunAll( ALACElementJob * jobs, uint32_t numJobs ) override;

		uint32_t					WorkerCount() const { return mWorkerCount; }

	private:
		void						WorkerLoop();

		uint32_t					mWorkerCount;
		std::vector<std::thread>	mThreads;

		std::mutex					mMutex;
		std::condition_variable		mWorkCv;	// workers: a new batch is available
		std::condition_variable		mDoneCv;	// RunAll: the current batch drained

		ALACElementJob *			mJobs;
		uint32_t					mNumJobs;
		uint32_t					mNextJob;
		uint32_t					mPending;
		int32_t						mFirstError;
		bool						mShutdown;
};

#endif /* __cplusplus */

#endif /* __ALACPARALLEL_H */
