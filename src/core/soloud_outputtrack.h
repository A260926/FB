/*
SoLoud audio engine
Output delivery cursor tracking - internal bookkeeping.

This file is part of the trimmed SoLoud task package. It implements the
per-voice machinery behind Soloud::prepareOutputTracking() /
getOutputCursor(): labels that follow PCM through the real resampling
chain, one independent POINT rounding per bus hop.
*/

#ifndef SOLOUD_OUTPUTTRACK_H
#define SOLOUD_OUTPUTTRACK_H

#include "soloud.h"
#include <string.h>

namespace SoLoud
{
	// "No source frame was delivered on this output frame" marker.
	static const unsigned long long OUTPUT_TRACK_NONE = (unsigned long long)-1;

	// Bookkeeping for one plain (non-bus) voice. A track exists only for
	// voices captured by prepareOutputTracking() and never changes size
	// afterwards; all mix-path work below is allocation free.
	class VoiceOutputTrack
	{
	public:
		// Handle and generation captured at prepare time. A stopped voice or
		// a reused slot fails validation because the play index no longer
		// matches.
		handle mHandle;
		unsigned int mPlayIndex;
		// Original source base rate, used for sourceSeconds.
		float mBaseRate;

		// Routing chain of bus handles:
		//   chain[0] = voice's immediate bus (0 when routed to root)
		//   chain[len-1] = 0 (root)
		// At most two buses, so the chain is at most three entries.
		handle mChain[4];
		unsigned int mChainLen;

		// One level per chain entry. Level i is filled while mixBus_internal
		// runs for the bus identified by mChain[i]. Level 0 is the voice's
		// own source domain; the last level is always the root.
		struct Level
		{
			// True for the root level, which stages one arbitrary-sized mix
			// request in the engine scratch instead of ping-pong 512-frame
			// resample blocks.
			bool mIsRoot;
			// Labels parallel to the carrier voice's two 512-frame resample
			// buffers (bus-domain levels only).
			unsigned long long mBlock[2][SAMPLE_GRANULARITY];
			// Selector mirrored from the carrier's resample buffer swaps.
			unsigned int mCurrent;
			// Root level only: absolute output frame at scratch index 0 for
			// the currently in-flight mix request.
			unsigned long long mRootStart;
			// Root level only: per-output-frame staging labels, sized at
			// prepare time from the backend buffer (the largest request).
			unsigned long long *mRootScratch;
			unsigned int mRootCapacity;
		};

		Level mLevel[4];

		// Source domain counters: total frames pulled with getAudio(), and
		// the absolute source frame at index 0 of the current resample block.
		unsigned long long mFramesRead;
		unsigned long long mBlockBase;

		// Published cursor state.
		bool mHasOutput;
		unsigned long long mSourceFrame;

		VoiceOutputTrack()
		{
			mHandle = 0;
			mPlayIndex = 0;
			mBaseRate = 0;
			mChainLen = 0;
			mFramesRead = 0;
			mBlockBase = 0;
			mHasOutput = false;
			mSourceFrame = 0;
			for (unsigned int i = 0; i < 4; i++)
			{
				mLevel[i].mIsRoot = false;
				mLevel[i].mCurrent = 0;
				mLevel[i].mRootStart = 0;
				mLevel[i].mRootScratch = NULL;
				mLevel[i].mRootCapacity = 0;
				for (unsigned int b = 0; b < 2; b++)
					for (unsigned int f = 0; f < SAMPLE_GRANULARITY; f++)
						mLevel[i].mBlock[b][f] = OUTPUT_TRACK_NONE;
			}
		}

		~VoiceOutputTrack()
		{
			for (unsigned int i = 0; i < 4; i++)
				delete[] mLevel[i].mRootScratch;
		}

		// Find the level filled while mixing for bus aBusHandle.
		// Returns -1 if this track does not flow through that bus.
		int findLevel(handle aBusHandle) const
		{
			for (unsigned int i = 0; i < mChainLen; i++)
				if (mChain[i] == aBusHandle)
				return (int)i;
			return -1;
		}
	};
};

#endif
