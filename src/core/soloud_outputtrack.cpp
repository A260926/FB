/*
SoLoud audio engine
Output delivery cursor tracking.

Implements Soloud::prepareOutputTracking(), getOutputCursor(),
setOutputSamplerate(), getOutputStreamTime() and the allocation-free
mix-path hooks that carry source-frame labels alongside PCM through every
POINT resampling hop (see soloud_outputtrack.h).

Labels move exactly like PCM:
  - a plain source read fills level 0 block labels with absolute source
    frame numbers;
  - every resample batch is mirrored with resample_point()'s integer
    source index, so each bus hop rounds independently;
  - ping-pong block swaps are mirrored per level and the fresh block is
    cleared, so cached labels stay attached to cached PCM;
  - the root bus stages one label per output frame; only frames that
    genuinely carry a source label update the published cursor.
*/

#include "soloud_internal.h"
#include "soloud_bus.h"
#include "soloud_outputtrack.h"
#include "soloud_thread.h"
#include <new>

// Same 20-bit fixed-point coordinates used by the resamplers in soloud.cpp.
#ifndef FIXPOINT_FRAC_BITS
#define FIXPOINT_FRAC_BITS 20
#define FIXPOINT_FRAC_MUL (1 << FIXPOINT_FRAC_BITS)
#endif

namespace SoLoud
{
	// Mirror resample_point(): integer part of the 20-bit fixed source
	// coordinate, evaluated independently for every output frame.
	static inline unsigned long long trackPointIndex(unsigned int aSrcOffsetFixed,
		unsigned int aStepFixed, unsigned int i)
	{
		return ((unsigned long long)aSrcOffsetFixed + (unsigned long long)i * aStepFixed)
			>> FIXPOINT_FRAC_BITS;
	}

	void Soloud::outputTrackReset_internal()
	{
		for (unsigned int v = 0; v < VOICE_COUNT; v++)
		{
			delete mOutputTrack[v];
			mOutputTrack[v] = NULL;
		}
		mTrackedVoiceCount = 0;
		mTrackCtxDepth = 0;
		mOutputTrackingEnabled = false;
		mOutputTrackingLocked = false;
		mOutputStreamTime = 0.0;
	}

	void Soloud::outputTrackBusEnter_internal(unsigned int aBus, unsigned int aSamples,
		float aSamplerate)
	{
		if (!mOutputTrackingEnabled)
			return;
		SOLOUD_ASSERT(mTrackCtxDepth < 4);
		unsigned int d = mTrackCtxDepth;
		mTrackCtxBus[d] = aBus;
		mTrackCtxSamples[d] = aSamples;
		mTrackCtxRate[d] = aSamplerate;
		mTrackCtxDepth = d + 1;

		if (aBus != 0)
			return;

		// Root bus: every track stages one label per requested output frame.
		// The root level sits one past the last chain entry.
		for (unsigned int t = 0; t < mTrackedVoiceCount; t++)
		{
			int ch = getVoiceFromHandle_internal(mTrackedVoiceHandle[t]);
			if (ch < 0)
				continue;
			VoiceOutputTrack *track = mOutputTrack[ch];
			if (!track)
				continue;
			VoiceOutputTrack::Level *root = &track->mLevel[track->mChainLen];
			SOLOUD_ASSERT(aSamples <= root->mRootCapacity);
			for (unsigned int i = 0; i < aSamples; i++)
				root->mRootScratch[i] = OUTPUT_TRACK_NONE;
		}
	}

	void Soloud::outputTrackBusExit_internal()
	{
		if (!mOutputTrackingEnabled)
			return;
		SOLOUD_ASSERT(mTrackCtxDepth > 0);
		unsigned int d = mTrackCtxDepth - 1;
		unsigned int bus = mTrackCtxBus[d];
		unsigned int samples = mTrackCtxSamples[d];
		mTrackCtxDepth = d;

		if (bus != 0)
			return;

		// Root bus: publish the last frame that genuinely carried source PCM
		// for each plain voice. NONE entries (delay, silence gaps, paused
		// subtrees) never publish, so the previous cursor value is preserved.
		for (unsigned int t = 0; t < mTrackedVoiceCount; t++)
		{
			int ch = getVoiceFromHandle_internal(mTrackedVoiceHandle[t]);
			if (ch < 0)
				continue;
			VoiceOutputTrack *track = mOutputTrack[ch];
			if (!track)
				continue;
			VoiceOutputTrack::Level *root = &track->mLevel[track->mChainLen];
			for (unsigned int i = 0; i < samples; i++)
			{
				unsigned long long label = root->mRootScratch[i];
				if (label != OUTPUT_TRACK_NONE)
				{
					track->mHasOutput = true;
					track->mSourceFrame = label;
				}
			}
		}
	}

	void Soloud::outputTrackReadAudio_internal(unsigned int aVoice, unsigned int aReadCount)
	{
		if (!mOutputTrackingEnabled || mTrackCtxDepth == 0)
			return;
		VoiceOutputTrack *track = mOutputTrack[aVoice];
		if (!track)
			return;
		// Plain voices are only consumed at the first bus level.
		if (mTrackCtxBus[mTrackCtxDepth - 1] != track->mChain[0])
			return;

		track->mBlockBase = track->mFramesRead;
		track->mFramesRead += aReadCount;

		VoiceOutputTrack::Level *level = &track->mLevel[0];
		unsigned long long *block = level->mBlock[level->mCurrent];
		for (unsigned int i = 0; i < aReadCount; i++)
			block[i] = track->mBlockBase + i;
		// The engine zero-fills the unused tail of a short read; it carries
		// no source frame.
		for (unsigned int i = aReadCount; i < SAMPLE_GRANULARITY; i++)
			block[i] = OUTPUT_TRACK_NONE;
	}

	void Soloud::outputTrackSwap_internal(unsigned int aCarrierVoice)
	{
		if (!mOutputTrackingEnabled || mTrackCtxDepth == 0)
			return;
		unsigned int bus = mTrackCtxBus[mTrackCtxDepth - 1];
		handle carrierHandle = getHandleFromVoice_internal(aCarrierVoice);

		for (unsigned int t = 0; t < mTrackedVoiceCount; t++)
		{
			int ch = getVoiceFromHandle_internal(mTrackedVoiceHandle[t]);
			if (ch < 0)
				continue;
			VoiceOutputTrack *track = mOutputTrack[ch];
			if (!track)
				continue;
			int k = track->findLevel(bus);
			if (k < 0)
				continue;
			// Level k is produced by the carrier feeding this bus: the plain
			// voice for k == 0, bus chain[k-1] for deeper hops.
			handle expected = (k == 0) ? track->mHandle : track->mChain[k - 1];
			if (expected != carrierHandle)
				continue;

			VoiceOutputTrack::Level *level = &track->mLevel[k];
			level->mCurrent ^= 1;
			// Fresh block: undelivered until a real read/resample writes a
			// label. A plain voice's level 0 is filled by the read hook; a
			// bus level is filled by its resample hook.
			unsigned long long *block = level->mBlock[level->mCurrent];
			for (unsigned int i = 0; i < SAMPLE_GRANULARITY; i++)
				block[i] = OUTPUT_TRACK_NONE;
		}
	}

	void Soloud::outputTrackResample_internal(unsigned int aCarrierVoice,
		unsigned int aOutOffset, unsigned int aWriteSamples)
	{
		if (!mOutputTrackingEnabled || mTrackCtxDepth == 0 || aWriteSamples == 0)
			return;
		unsigned int d = mTrackCtxDepth - 1;
		unsigned int bus = mTrackCtxBus[d];
		handle carrierHandle = getHandleFromVoice_internal(aCarrierVoice);
		AudioSourceInstance *carrier = mVoice[aCarrierVoice];
		if (!carrier)
			return;
		// Same fixed step the engine uses for this carrier at this bus.
		float busRate = mTrackCtxRate[d];
		unsigned int stepFixed = (unsigned int)floor(
			(carrier->mSamplerate / busRate) * FIXPOINT_FRAC_MUL);
		unsigned int srcOffsetFixed = carrier->mSrcOffset;

		for (unsigned int t = 0; t < mTrackedVoiceCount; t++)
		{
			int ch = getVoiceFromHandle_internal(mTrackedVoiceHandle[t]);
			if (ch < 0)
				continue;
			VoiceOutputTrack *track = mOutputTrack[ch];
			if (!track)
				continue;
			int k = track->findLevel(bus);
			if (k < 0)
				continue;
			handle expected = (k == 0) ? track->mHandle : track->mChain[k - 1];
			if (expected != carrierHandle)
				continue;

			VoiceOutputTrack::Level *srcLevel = &track->mLevel[k];
			VoiceOutputTrack::Level *dstLevel = &track->mLevel[k + 1];
			const unsigned long long *srcBlock = srcLevel->mBlock[srcLevel->mCurrent];
			bool toRoot = (k + 1 == (int)track->mChainLen);

			for (unsigned int i = 0; i < aWriteSamples; i++)
			{
				unsigned long long srcIdx = trackPointIndex(srcOffsetFixed, stepFixed, i);
				unsigned long long label = (srcIdx < SAMPLE_GRANULARITY)
					? srcBlock[srcIdx] : OUTPUT_TRACK_NONE;
				if (toRoot)
					dstLevel->mRootScratch[aOutOffset + i] = label;
				else
					dstLevel->mBlock[dstLevel->mCurrent][aOutOffset + i] = label;
			}
		}
	}

	result Soloud::prepareOutputTracking()
	{
		if (mBackendCleanupFunc == NULL)
			return INVALID_PARAMETER; // not initialized
		if (mBackendID != NULLDRIVER)
			return INVALID_PARAMETER;

		lockAudioMutex_internal();

		if (mOutputTrackingLocked)
		{
			unlockAudioMutex_internal();
			return INVALID_PARAMETER; // mixing already started
		}
		if (mOutputTrackingEnabled)
		{
			// Same fixed configuration; repeating is a no-op.
			unlockAudioMutex_internal();
			return SO_NO_ERROR;
		}

		// Build one track per plain (non-bus) voice, resolving the fixed
		// bus routing chain up front.
		struct Planned
		{
			unsigned int voice;
			handle chain[4];
			unsigned int chainLen;
		};
		Planned planned[VOICE_COUNT];
		unsigned int plannedCount = 0;

		for (unsigned int v = 0; v < mHighestVoice; v++)
		{
			AudioSourceInstance *voice = mVoice[v];
			if (!voice)
				continue;
			if (dynamic_cast<BusInstance *>(voice) != NULL)
				continue;

			Planned *p = &planned[plannedCount++];
			p->voice = v;
			p->chainLen = 0;
			unsigned int bus = voice->mBusHandle;
			while (bus != 0)
			{
				// Supported routing is at most two buses deep.
				if (p->chainLen >= 2)
				{
					unlockAudioMutex_internal();
					return INVALID_PARAMETER; // more than two buses deep
				}
				int bch = getVoiceFromHandle_internal(bus);
				if (bch < 0 || dynamic_cast<BusInstance *>(mVoice[bch]) == NULL)
				{
					unlockAudioMutex_internal();
					return INVALID_PARAMETER;
				}
				p->chain[p->chainLen++] = bus;
				bus = mVoice[bch]->mBusHandle;
			}
			p->chain[p->chainLen++] = 0; // root terminator
		}

		for (unsigned int i = 0; i < plannedCount; i++)
		{
			Planned *p = &planned[i];
			VoiceOutputTrack *track = new (std::nothrow) VoiceOutputTrack();
			if (!track)
			{
				outputTrackReset_internal();
				unlockAudioMutex_internal();
				return OUT_OF_MEMORY;
			}
			track->mHandle = getHandleFromVoice_internal(p->voice);
			track->mPlayIndex = mVoice[p->voice]->mPlayIndex;
			track->mBaseRate = mVoice[p->voice]->mBaseSamplerate;
			track->mChainLen = p->chainLen;
			for (unsigned int k = 0; k < p->chainLen; k++)
			{
				track->mChain[k] = p->chain[k];
				if (p->chain[k] == 0)
				{
					// Root level is one past the root chain entry.
					VoiceOutputTrack::Level *root = &track->mLevel[k + 1];
					root->mIsRoot = true;
					root->mRootCapacity = mScratchSize;
					root->mRootScratch = new (std::nothrow)
						unsigned long long[mScratchSize];
					if (!root->mRootScratch)
					{
						delete track;
						outputTrackReset_internal();
						unlockAudioMutex_internal();
						return OUT_OF_MEMORY;
					}
					for (unsigned int f = 0; f < mScratchSize; f++)
						root->mRootScratch[f] = OUTPUT_TRACK_NONE;
				}
			}
			mOutputTrack[p->voice] = track;
			mTrackedVoiceHandle[mTrackedVoiceCount++] = track->mHandle;
		}

		mOutputTrackingEnabled = true;
		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	result Soloud::getOutputCursor(handle aVoiceHandle, OutputCursor *aOut) const
	{
		if (aOut == NULL)
			return INVALID_PARAMETER;
		// Voice groups are not plain voices.
		if ((aVoiceHandle & 0xfffff000) == 0xfffff000)
			return INVALID_PARAMETER;
		if (!mOutputTrackingEnabled)
			return INVALID_PARAMETER;

		// Lock directly: this is a const entry point.
		Thread::lockMutex(mAudioThreadMutex);
		int ch = getVoiceFromHandle_internal(aVoiceHandle);
		// Reject expired handles and reused slots: the track must still belong
		// to this exact handle/generation.
		if (ch < 0 || mOutputTrack[ch] == NULL ||
			mOutputTrack[ch]->mHandle != aVoiceHandle)
		{
			Thread::unlockMutex(mAudioThreadMutex);
			return INVALID_PARAMETER;
		}
		const VoiceOutputTrack *track = mOutputTrack[ch];
		OutputCursor result;
		result.hasOutput = track->mHasOutput;
		result.sourceFrame = track->mSourceFrame;
		result.sourceSeconds = track->mHasOutput
			? ((double)track->mSourceFrame / (double)track->mBaseRate) : 0.0;
		Thread::unlockMutex(mAudioThreadMutex);

		*aOut = result;
		return SO_NO_ERROR;
	}

	result Soloud::setOutputSamplerate(unsigned int aRate)
	{
		if (!(aRate == 32000 || aRate == 44100 || aRate == 48000 || aRate == 96000))
			return INVALID_PARAMETER;
		if (mBackendCleanupFunc == NULL)
			return INVALID_PARAMETER; // not initialized
		// Any other initialized backend cannot switch rate through the null
		// driver path.
		if (mBackendID != NULLDRIVER)
			return NOT_IMPLEMENTED;
		if (!mOutputTrackingEnabled)
			return INVALID_PARAMETER;

		lockAudioMutex_internal();
		// Same rate: success with no side effects.
		// Only the root rate changes. Source formats, bus rates, fractional
		// source coordinates, the 512-frame caches and filter instances are
		// all left untouched.
		mSamplerate = aRate;
		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	double Soloud::getOutputStreamTime() const
	{
		return mOutputStreamTime;
	}
};
