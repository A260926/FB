/*
SoLoud audio engine
Copyright (c) 2013-2015 Jari Komppa

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

   1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.

   2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.

   3. This notice may not be removed or altered from any source
   distribution.
*/

#include "soloud.h"
#include <algorithm>
#include <string.h>

// Voice group operations and optional per-bus voice quotas

namespace SoLoud
{
	// Create a voice group. Returns 0 if unable (out of voice groups / out of memory)
	handle Soloud::createVoiceGroup()
	{
		lockAudioMutex_internal();

		unsigned int i;
		// Check if there's any deleted voice groups and re-use if found
		for (i = 0; i < mVoiceGroupCount; i++)
		{
			if (mVoiceGroup[i] == NULL)
			{
				mVoiceGroup[i] = new unsigned int[17];
				if (mVoiceGroup[i] == NULL)
				{
					unlockAudioMutex_internal();
					return 0;
				}
				mVoiceGroup[i][0] = 16;
				mVoiceGroup[i][1] = 0;
				unlockAudioMutex_internal();
				return 0xfffff000 | i;
			}		
		}
		if (mVoiceGroupCount == 4096)
		{
			unlockAudioMutex_internal();
			return 0;
		}
		unsigned int oldcount = mVoiceGroupCount;
		if (mVoiceGroupCount == 0)
		{
			mVoiceGroupCount = 4;
		}
		mVoiceGroupCount *= 2;
		unsigned int **vg = new unsigned int * [mVoiceGroupCount];
		if (vg == NULL)
		{
			mVoiceGroupCount = oldcount;
			unlockAudioMutex_internal();
			return 0;
		}
		for (i = 0; i < oldcount; i++)
		{
			vg[i] = mVoiceGroup[i];
		}

		for (; i < mVoiceGroupCount; i++)
		{
			vg[i] = NULL;
		}

		delete[] mVoiceGroup;
		mVoiceGroup = vg;
		i = oldcount;
		mVoiceGroup[i] = new unsigned int[17];
		if (mVoiceGroup[i] == NULL)
		{
			unlockAudioMutex_internal();
			return 0;
		}
		mVoiceGroup[i][0] = 16;
		mVoiceGroup[i][1] = 0;
		unlockAudioMutex_internal();
		return 0xfffff000 | i;
	}

	// Destroy a voice group. 
	result Soloud::destroyVoiceGroup(handle aVoiceGroupHandle)
	{
		if (!isVoiceGroup(aVoiceGroupHandle))
			return INVALID_PARAMETER;
		int c = aVoiceGroupHandle & 0xfff;
		
		lockAudioMutex_internal();
		delete[] mVoiceGroup[c];
		mVoiceGroup[c] = NULL;
		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	// Add a voice handle to a voice group
	result Soloud::addVoiceToGroup(handle aVoiceGroupHandle, handle aVoiceHandle)
	{
		if (!isVoiceGroup(aVoiceGroupHandle))
			return INVALID_PARAMETER;
		
		// Don't consider adding invalid voice handles as an error, since the voice may just have ended.
		if (!isValidVoiceHandle(aVoiceHandle))
			return SO_NO_ERROR;

		trimVoiceGroup_internal(aVoiceGroupHandle);
		
		int c = aVoiceGroupHandle & 0xfff;
		unsigned int i;

		lockAudioMutex_internal();

		for (i = 1; i < mVoiceGroup[c][0]; i++)
		{
			if (mVoiceGroup[c][i] == aVoiceHandle)
			{
				unlockAudioMutex_internal();
				return SO_NO_ERROR; // already there
			}

			if (mVoiceGroup[c][i] == 0)
			{
				mVoiceGroup[c][i] = aVoiceHandle;
				mVoiceGroup[c][i + 1] = 0;
				
				unlockAudioMutex_internal();
				return SO_NO_ERROR;
			}
		}
		
		// Full group, allocate more memory
		unsigned int * n = new unsigned int[mVoiceGroup[c][0] * 2 + 1];
		if (n == NULL)
		{
			unlockAudioMutex_internal();
			return OUT_OF_MEMORY;
		}
		for (i = 0; i < mVoiceGroup[c][0]; i++)
			n[i] = mVoiceGroup[c][i];
		n[n[0]] = aVoiceHandle;
		n[n[0]+1] = 0;
		n[0] *= 2;
		delete[] mVoiceGroup[c];
		mVoiceGroup[c] = n;
		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	// Is this handle a valid voice group?
	bool Soloud::isVoiceGroup(handle aVoiceGroupHandle)
	{
		if ((aVoiceGroupHandle & 0xfffff000) != 0xfffff000)
			return 0;
		unsigned int c = aVoiceGroupHandle & 0xfff;
		if (c >= mVoiceGroupCount)
			return 0;

		lockAudioMutex_internal();
		bool res = mVoiceGroup[c] != NULL;		
		unlockAudioMutex_internal();

		return res;
	}

	// Is this voice group empty?
	bool Soloud::isVoiceGroupEmpty(handle aVoiceGroupHandle)
	{
		// If not a voice group, yeah, we're empty alright..
		if (!isVoiceGroup(aVoiceGroupHandle))
			return 1;
		trimVoiceGroup_internal(aVoiceGroupHandle);
		int c = aVoiceGroupHandle & 0xfff;

		lockAudioMutex_internal();
		bool res = mVoiceGroup[c][1] == 0;
		unlockAudioMutex_internal();

		return res;
	}

	// Remove all non-active voices from group
	void Soloud::trimVoiceGroup_internal(handle aVoiceGroupHandle)
	{
		if (!isVoiceGroup(aVoiceGroupHandle))
			return;
		int c = aVoiceGroupHandle & 0xfff;

		lockAudioMutex_internal();
		// empty group
		if (mVoiceGroup[c][1] == 0)
		{
			unlockAudioMutex_internal();
			return;
		}

		unsigned int i;
		// first item in voice group is number of allocated indices
		for (i = 1; i < mVoiceGroup[c][0]; i++)
		{
			// If we hit a voice in the group that's not set, we're done
			if (mVoiceGroup[c][i] == 0) 
			{
				unlockAudioMutex_internal();
				return;
			}
			
			unlockAudioMutex_internal();
			while (!isValidVoiceHandle(mVoiceGroup[c][i])) // function locks mutex, so we need to unlock it before the call
			{
				lockAudioMutex_internal();
				// current index is an invalid handle, move all following handles backwards
				unsigned int j;
				for (j = i; j < mVoiceGroup[c][0] - 1; j++)
				{
					mVoiceGroup[c][j] = mVoiceGroup[c][j + 1];
					// not a full group, we can stop copying
					if (mVoiceGroup[c][j] == 0)
						break;
				}
				// be sure to mark the last one as unused in any case
				mVoiceGroup[c][mVoiceGroup[c][0] - 1] = 0;
				// did we end up with an empty group? we're done then
				if (mVoiceGroup[c][i] == 0)
				{
					unlockAudioMutex_internal();
					return;
				}
				unlockAudioMutex_internal();
			}
			lockAudioMutex_internal();
		}
		unlockAudioMutex_internal();
	}

	handle *Soloud::voiceGroupHandleToArray_internal(handle aVoiceGroupHandle) const
	{
		if ((aVoiceGroupHandle & 0xfffff000) != 0xfffff000)
			return NULL;
		unsigned int c = aVoiceGroupHandle & 0xfff;
		if (c >= mVoiceGroupCount)
			return NULL;
		if (mVoiceGroup[c] == NULL)
			return NULL;
		return mVoiceGroup[c] + 1;
	}

	//////////////////////////////////////////////////////////////////////////
	// Optional per-bus voice quotas
	//////////////////////////////////////////////////////////////////////////

	result Soloud::setBusVoiceQuota(handle aBusHandle, unsigned int aMinimumVoices, int aPriority)
	{
		// A voice-group handle (top bits set) or handle 0 is not a Bus voice.
		if (aBusHandle == 0 || (aBusHandle & 0xfffff000u) == 0xfffff000u)
			return INVALID_PARAMETER;

		lockAudioMutex_internal();
		int ch = getVoiceFromHandle_internal(aBusHandle);
		if (ch < 0 || mVoice[ch] == 0)
		{
			unlockAudioMutex_internal();
			return INVALID_PARAMETER;
		}

		// Re-configuring the exact same handle updates the record in place.
		for (unsigned int i = 0; i < mBusQuotaCount; i++)
		{
			if (mBusQuotas[i].mBusHandle == aBusHandle)
			{
				mBusQuotas[i].mMinimum = aMinimumVoices;
				mBusQuotas[i].mPriority = aPriority;
				mActiveVoiceDirty = true;
				unlockAudioMutex_internal();
				return SO_NO_ERROR;
			}
		}

		if (mBusQuotaCount == mBusQuotaCapacity)
		{
			unsigned int newCapacity = mBusQuotaCapacity ? mBusQuotaCapacity * 2 : 8;
			BusVoiceQuotaRecord *newTable = new BusVoiceQuotaRecord[newCapacity]();
			if (newTable == 0)
			{
				unlockAudioMutex_internal();
				return OUT_OF_MEMORY;
			}
			for (unsigned int i = 0; i < mBusQuotaCount; i++)
				newTable[i] = mBusQuotas[i];
			delete[] mBusQuotas;
			mBusQuotas = newTable;
			mBusQuotaCapacity = newCapacity;
		}

		BusVoiceQuotaRecord &rec = mBusQuotas[mBusQuotaCount++];
		memset(&rec, 0, sizeof(rec));
		rec.mBusHandle = aBusHandle;
		rec.mMinimum = aMinimumVoices;
		rec.mPriority = aPriority;
		rec.mSequence = ++mBusQuotaSequence;
		rec.mBusValid = true;

		mActiveVoiceDirty = true;
		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	result Soloud::clearBusVoiceQuota(handle aBusHandle)
	{
		lockAudioMutex_internal();
		for (unsigned int i = 0; i < mBusQuotaCount; i++)
		{
			if (mBusQuotas[i].mBusHandle == aBusHandle)
			{
				// Shift to keep table indices and configuration order stable.
				for (unsigned int j = i + 1; j < mBusQuotaCount; j++)
					mBusQuotas[j - 1] = mBusQuotas[j];
				mBusQuotaCount--;
				mActiveVoiceDirty = true;
				unlockAudioMutex_internal();
				return SO_NO_ERROR;
			}
		}
		unlockAudioMutex_internal();
		return INVALID_PARAMETER;
	}

	void Soloud::clearBusVoiceQuotas()
	{
		lockAudioMutex_internal();
		mBusQuotaCount = 0;
		mActiveVoiceDirty = true;
		unlockAudioMutex_internal();
	}

	unsigned int Soloud::getBusVoiceQuotaCount()
	{
		lockAudioMutex_internal();
		unsigned int c = mBusQuotaCount;
		unlockAudioMutex_internal();
		return c;
	}

	result Soloud::getBusVoiceQuotaInfo(unsigned int aIndex, BusVoiceQuotaInfo &aInfo)
	{
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		if (aIndex >= mBusQuotaCount)
		{
			unlockAudioMutex_internal();
			return INVALID_PARAMETER;
		}
		const BusVoiceQuotaRecord &r = mBusQuotas[aIndex];
		memset(&aInfo, 0, sizeof(aInfo));
		aInfo.mBusHandle = r.mBusHandle;
		aInfo.mMinimumVoices = r.mMinimum;
		aInfo.mPriority = r.mPriority;
		aInfo.mSequence = r.mSequence;
		aInfo.mRecordConfigured = true;
		aInfo.mBusValid = r.mBusValid;
		aInfo.mBusPaused = r.mBusPaused;
		aInfo.mEligibleChildren = r.mEligibleChildren;
		aInfo.mReservedChildren = r.mReservedChildren;
		aInfo.mSelectedChildren = r.mSelectedChildren;
		aInfo.mTickOnlyChildren = r.mTickOnlyChildren;
		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	result Soloud::getVoiceSelectionReport(VoiceSelectionReport &aReport)
	{
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		aReport = mLastPlanReport;
		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	unsigned int Soloud::getActiveVoiceHandles(handle *aHandles, unsigned int aMaxHandles)
	{
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		unsigned int n = mActiveVoiceCount;
		if (aHandles && aMaxHandles)
		{
			unsigned int copy = n < aMaxHandles ? n : aMaxHandles;
			for (unsigned int i = 0; i < copy; i++)
				aHandles[i] = getHandleFromVoice_internal(mActiveVoice[i]);
		}
		unlockAudioMutex_internal();
		return n;
	}

	void Soloud::calcActiveVoices_internal()
	{
		mActiveVoiceDirty = false;

		// Quota path is opt-in: only used when at least one quota record still
		// targets a live Bus handle. Otherwise the original selection runs exactly.
		if (mBusQuotaCount > 0 && calcQuotaActivePlan_internal())
		{
			mapResampleBuffers_internal();
			updateSelectionReport_internal(true);
			return;
		}

		calcLegacyActiveVoices_internal();
		updateSelectionReport_internal(false);
	}

	void Soloud::updateSelectionReport_internal(bool aQuotaUsed)
	{
		VoiceSelectionReport &r = mLastPlanReport;
		memset(&r, 0, sizeof(r));
		r.mQuotaPlannerActive = aQuotaUsed;
		r.mBudget = mMaxActiveVoices;

		for (unsigned int v = 0; v < mHighestVoice && v < VOICE_COUNT; v++)
		{
			AudioSourceInstance *q = mVoice[v];
			if (!q)
				continue;
			r.mLiveVoiceCount++;
			unsigned int f = q->mFlags;
			bool paused = (f & AudioSourceInstance::PAUSED) != 0;
			bool inaudible = (f & AudioSourceInstance::INAUDIBLE) != 0;
			bool tick = (f & AudioSourceInstance::INAUDIBLE_TICK) != 0;
			if (paused)
				r.mPausedCount++;
			if (inaudible && tick && !paused)
				r.mTickOnlyCount++;
			else if (!paused && !inaudible)
				r.mRenderableCount++;
			else if (inaudible && !tick)
				r.mSilentInaudibleCount++;
		}

		r.mPlanCount = mActiveVoiceCount;
		for (unsigned int i = 0; i < mActiveVoiceCount; i++)
		{
			unsigned int v = mActiveVoice[i];
			if (v >= VOICE_COUNT || !mVoice[v])
				continue;
			unsigned int f = mVoice[v]->mFlags;
			if ((f & (AudioSourceInstance::PAUSED | AudioSourceInstance::INAUDIBLE)) == 0)
				r.mPlanRenderable++;
			else if ((f & AudioSourceInstance::INAUDIBLE) &&
			         (f & AudioSourceInstance::INAUDIBLE_TICK))
				r.mPlanTickOnly++;
		}

		r.mQuotaRecordCount = mBusQuotaCount;
		unsigned int valid = 0;
		unsigned int reserved = 0;
		for (unsigned int i = 0; i < mBusQuotaCount; i++)
		{
			BusVoiceQuotaRecord &rec = mBusQuotas[i];
			int ch = getVoiceFromHandle_internal(rec.mBusHandle);
			bool ok = (ch >= 0 && mVoice[ch] != 0);
			rec.mBusValid = ok;
			if (ok)
			{
				valid++;
				rec.mBusPaused = (mVoice[ch]->mFlags & AudioSourceInstance::PAUSED) != 0;
			}
			else
			{
				// A stale handle must never influence a new instance; drop the
				// per-plan statistics so reports cannot claim otherwise.
				rec.mBusPaused = false;
				rec.mEligibleChildren = 0;
				rec.mReservedChildren = 0;
				rec.mSelectedChildren = 0;
				rec.mTickOnlyChildren = 0;
			}
			reserved += rec.mReservedChildren;
		}
		r.mQuotaValidCount = valid;
		r.mQuotaReservedTotal = reserved;
	}

	// Quota-aware active voice plan.
	//
	// Plan budget is mMaxActiveVoices, identical to the legacy cap. Every entry
	// in mActiveVoice is one rendered/ticked voice slot; a Bus voice is one slot
	// that is shared by all of its selected descendants. Selection order:
	//   1. mandatory must-tick inaudible voices (with their bus chains);
	//   2. quota reservations, quotas processed by explicit stable priority
	//      (priority desc, configuration sequence asc), each Bus' direct
	//      children ranked by overall volume desc then voice slot asc;
	//   3. all remaining renderable voices compete by the same stable volume
	//      ranking, adding a voice only when its whole child-to-root bus chain
	//      fits (chain slots are committed once and shared).
	// Paused voices are never planned; a voice behind a paused/dangling bus
	// chain is ineligible. No heap allocation happens on this path.
	bool Soloud::calcQuotaActivePlan_internal()
	{
		const unsigned int B = mMaxActiveVoices;
		if (B == 0 || mBusQuotaCount == 0)
			return false;

		QuotaPlanScratch &s = mQuotaScratch;
		memset(s.mInPlan, 0, sizeof(s.mInPlan));
		unsigned int planCount = 0;
		unsigned int rank[VOICE_COUNT];

		// Reset per-record runtime statistics.
		for (unsigned int q = 0; q < mBusQuotaCount; q++)
		{
			BusVoiceQuotaRecord &rec = mBusQuotas[q];
			rec.mEligibleChildren = 0;
			rec.mReservedChildren = 0;
			rec.mSelectedChildren = 0;
			rec.mTickOnlyChildren = 0;
			rec.mBusValid = false;
			rec.mBusPaused = false;
		}

		// Validate quota handles (generation-checked) and build the stable
		// contention order.
		unsigned int qOrderCount = 0;
		bool anyValid = false;
		for (unsigned int q = 0; q < mBusQuotaCount && q < VOICE_COUNT; q++)
		{
			int ch = getVoiceFromHandle_internal(mBusQuotas[q].mBusHandle);
			if (ch >= 0 && mVoice[ch] != 0)
			{
				mBusQuotas[q].mBusValid = true;
				mBusQuotas[q].mBusPaused =
					(mVoice[ch]->mFlags & AudioSourceInstance::PAUSED) != 0;
				anyValid = true;
				s.mOrderVoice[qOrderCount++] = q;
			}
		}
		if (!anyValid)
			return false;

		std::sort(s.mOrderVoice, s.mOrderVoice + qOrderCount,
			[this](unsigned int a, unsigned int b) {
				const BusVoiceQuotaRecord &ra = mBusQuotas[a];
				const BusVoiceQuotaRecord &rb = mBusQuotas[b];
				if (ra.mPriority != rb.mPriority)
					return ra.mPriority > rb.mPriority;
				return ra.mSequence < rb.mSequence;
			});

		// Parent bus voice for every live voice. mParentVoice[v] is:
		//   -1 : routed to the root mix (mBusHandle == 0);
		//   -2 : the referenced Bus handle does not resolve (dangling).
		for (unsigned int v = 0; v < mHighestVoice && v < VOICE_COUNT; v++)
		{
			s.mParentVoice[v] = -1;
			AudioSourceInstance *q = mVoice[v];
			if (!q)
				continue;
			if (q->mBusHandle != 0)
			{
				int p = getVoiceFromHandle_internal(q->mBusHandle);
				if (p >= 0 && p < (int)VOICE_COUNT && mVoice[p] != 0)
					s.mParentVoice[v] = p;
				else
					s.mParentVoice[v] = -2;
			}
		}

		// A chain is usable when the voice itself and every Bus ancestor are
		// live and not paused (a paused Bus silences its whole subtree).
		auto chainUsable = [&](unsigned int v) -> bool {
			unsigned int x = v;
			unsigned int guard = 0;
			for (;;)
			{
				AudioSourceInstance *q = mVoice[x];
				if (!q)
					return false;
				if (q->mFlags & AudioSourceInstance::PAUSED)
					return false;
				int p = s.mParentVoice[x];
				if (p == -1)
					return true;
				if (p == -2)
					return false;
				x = (unsigned int)p;
				if (++guard > VOICE_COUNT)
					return false;
			}
		};

		// Number of not-yet-committed slots the chain of v would add.
		auto chainMarginal = [&](unsigned int v) -> unsigned int {
			unsigned int cost = 0;
			unsigned int x = v;
			unsigned int guard = 0;
			for (;;)
			{
				if (!s.mInPlan[x])
					cost++;
				int p = s.mParentVoice[x];
				if (p < 0)
					break;
				x = (unsigned int)p;
				if (++guard > VOICE_COUNT)
					break;
			}
			return cost;
		};

		// Commit v and every Bus level on its child-to-root chain; each Bus
		// voice is added at most once and is shared by all selected descendants.
		auto commitChain = [&](unsigned int v) {
			unsigned int x = v;
			unsigned int guard = 0;
			for (;;)
			{
				if (!s.mInPlan[x])
				{
					s.mInPlan[x] = 1;
					s.mPlanVoice[planCount++] = x;
				}
				int p = s.mParentVoice[x];
				if (p < 0)
					break;
				x = (unsigned int)p;
				if (++guard > VOICE_COUNT)
					break;
			}
		};

		auto isTickOnly = [&](unsigned int v) -> bool {
			AudioSourceInstance *q = mVoice[v];
			return q &&
				(q->mFlags & AudioSourceInstance::INAUDIBLE) &&
				(q->mFlags & AudioSourceInstance::INAUDIBLE_TICK) &&
				!(q->mFlags & AudioSourceInstance::PAUSED);
		};

		auto isRenderable = [&](unsigned int v) -> bool {
			AudioSourceInstance *q = mVoice[v];
			return q &&
				!(q->mFlags & (AudioSourceInstance::PAUSED | AudioSourceInstance::INAUDIBLE));
		};

		// Stable volume ranking: higher overall volume first; equal volumes keep
		// the stable voice slot (allocation/enumeration) order.
		auto volumeRankLess = [this](unsigned int a, unsigned int b) -> bool {
			float va = mVoice[a]->mOverallVolume;
			float vb = mVoice[b]->mOverallVolume;
			if (va > vb)
				return true;
			if (va < vb)
				return false;
			return a < b;
		};

		// Phase 1: must-tick inaudible sources keep advancing exactly as before;
		// they are mandatory plan entries (with their routing chains) but are
		// counted separately from voices actually sent to the mix.
		for (unsigned int v = 0; v < mHighestVoice && v < VOICE_COUNT; v++)
		{
			if (isTickOnly(v) && chainUsable(v))
			{
				unsigned int marginal = chainMarginal(v);
				if (planCount + marginal <= B)
					commitChain(v);
			}
		}

		// Phase 2: reserve the minimum for each quota in stable priority order.
		for (unsigned int oi = 0; oi < qOrderCount; oi++)
		{
			BusVoiceQuotaRecord &rec = mBusQuotas[s.mOrderVoice[oi]];

			unsigned int kidCount = 0;
			for (unsigned int v = 0; v < mHighestVoice && v < VOICE_COUNT; v++)
			{
				AudioSourceInstance *q = mVoice[v];
				if (!q)
					continue;
				if (q->mBusHandle != rec.mBusHandle)
					continue;
				if (!isRenderable(v) || !chainUsable(v))
					continue;
				rank[kidCount++] = v;
			}
			std::sort(rank, rank + kidCount, volumeRankLess);
			rec.mEligibleChildren = kidCount;

			unsigned int wanted = rec.mMinimum < kidCount ? rec.mMinimum : kidCount;
			for (unsigned int k = 0; k < wanted; k++)
			{
				unsigned int v = rank[k];
				unsigned int marginal = chainMarginal(v);
				if (planCount + marginal > B)
				{
					// The shared chain overhead is identical for sibling
					// children of this Bus, so no further reservation fits.
					break;
				}
				commitChain(v);
				rec.mReservedChildren++;
			}
		}

		// Phase 3: fill every remaining slot by the existing overall-volume
		// competition with the same stable tie-break. A candidate is added only
		// when its complete bus chain fits; chain slots are shared.
		unsigned int candCount = 0;
		for (unsigned int v = 0; v < mHighestVoice && v < VOICE_COUNT; v++)
		{
			if (mVoice[v] && isRenderable(v) && chainUsable(v) && !s.mInPlan[v])
				rank[candCount++] = v;
		}
		std::sort(rank, rank + candCount, volumeRankLess);
		for (unsigned int i = 0; i < candCount; i++)
		{
			unsigned int v = rank[i];
			unsigned int marginal = chainMarginal(v);
			if (planCount + marginal <= B)
				commitChain(v);
		}

		// Publish the plan in the same array the mix path iterates.
		mActiveVoiceCount = planCount;
		for (unsigned int i = 0; i < planCount; i++)
			mActiveVoice[i] = s.mPlanVoice[i];

		// Per-Bus last-plan direct-child counters for the report.
		for (unsigned int q = 0; q < mBusQuotaCount; q++)
		{
			BusVoiceQuotaRecord &rec = mBusQuotas[q];
			if (!rec.mBusValid)
				continue;
			unsigned int selected = 0;
			unsigned int tickOnly = 0;
			for (unsigned int i = 0; i < mActiveVoiceCount; i++)
			{
				unsigned int v = mActiveVoice[i];
				AudioSourceInstance *qz = mVoice[v];
				if (!qz || qz->mBusHandle != rec.mBusHandle)
					continue;
				unsigned int f = qz->mFlags;
				if ((f & (AudioSourceInstance::PAUSED | AudioSourceInstance::INAUDIBLE)) == 0)
					selected++;
				else if ((f & AudioSourceInstance::INAUDIBLE) &&
				         (f & AudioSourceInstance::INAUDIBLE_TICK))
					tickOnly++;
			}
			rec.mSelectedChildren = selected;
			rec.mTickOnlyChildren = tickOnly;
		}

		return true;
	}

}
