/*
SoLoud audio engine
Copyright (c) 2013-2020 Jari Komppa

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

   2. Altered source versions must be plainly marked as such, and must not
   be misrepresented as being the original software.

   3. This notice may not be removed or altered from any source
   distribution.
*/

#include <string.h>
#include <algorithm>
#include "soloud.h"

// Optional per-bus voice quotas.
//
// A quota reserves a minimum number of a bus' direct child voices in the
// active voice plan. The rest of the active voice budget is filled the usual
// way, by competing on overall volume. Nested busses are handled as
// individual levels: every bus between a selected child and the root takes
// exactly one active voice slot, and that slot is shared between all the
// children that need it.

namespace SoLoud
{
	static bool isBusVoice_internal(AudioSourceInstance *aVoice)
	{
		return aVoice != 0 && (aVoice->mFlags & AudioSourceInstance::BUS) != 0;
	}

	static bool isTickOnlyVoice_internal(AudioSourceInstance *aVoice)
	{
		// Bus instances are routed through the mixer even though they are
		// also flagged INAUDIBLE_TICK; they are not tick-only.
		return aVoice != 0 &&
			!(aVoice->mFlags & AudioSourceInstance::BUS) &&
			(aVoice->mFlags & AudioSourceInstance::INAUDIBLE) != 0 &&
			(aVoice->mFlags & AudioSourceInstance::INAUDIBLE_TICK) != 0;
	}

	// Is the given bus handle (and every bus above it) live and unpaused?
	// This does not look at the plan, only at the playing state.
	static bool busChainRenderable_internal(Soloud *aSoloud, handle aBusHandle)
	{
		unsigned int guard = 0;
		while (aBusHandle != 0)
		{
			int idx = aSoloud->getVoiceFromHandle_internal(aBusHandle);
			if (idx < 0)
				return false;
			AudioSourceInstance *voice = aSoloud->mVoice[idx];
			if (!isBusVoice_internal(voice))
				return false;
			if (voice->mFlags & AudioSourceInstance::PAUSED)
				return false;
			aBusHandle = voice->mBusHandle;
			if (++guard > VOICE_COUNT)
				return false;
		}
		return true;
	}

	// Is every bus level between the voice and the root part of this plan?
	static bool busChainPlanned_internal(Soloud *aSoloud, handle aBusHandle)
	{
		unsigned int guard = 0;
		while (aBusHandle != 0)
		{
			int idx = aSoloud->getVoiceFromHandle_internal(aBusHandle);
			if (idx < 0)
				return false;
			AudioSourceInstance *voice = aSoloud->mVoice[idx];
			if (!isBusVoice_internal(voice))
				return false;
			if (!aSoloud->mVoicePlanFlag[idx])
				return false;
			aBusHandle = voice->mBusHandle;
			if (++guard > VOICE_COUNT)
				return false;
		}
		return true;
	}

	int Soloud::findBusVoiceQuota_internal(handle aBusHandle) const
	{
		unsigned int i;
		for (i = 0; i < mBusVoiceQuotaCount; i++)
		{
			if (mBusVoiceQuotaHandle[i] == aBusHandle)
				return (int)i;
		}
		return -1;
	}

	void Soloud::pruneBusVoiceQuotas_internal()
	{
		unsigned int i = 0;
		while (i < mBusVoiceQuotaCount)
		{
			int idx = getVoiceFromHandle_internal(mBusVoiceQuotaHandle[i]);
			if (idx < 0 || !isBusVoice_internal(mVoice[idx]))
			{
				// The handle no longer resolves to the bus instance the
				// quota was configured for. Drop it so it cannot leak onto
				// a later playback instance that happens to reuse the slot.
				unsigned int j;
				for (j = i; j + 1 < mBusVoiceQuotaCount; j++)
				{
					mBusVoiceQuotaHandle[j] = mBusVoiceQuotaHandle[j + 1];
					mBusVoiceQuotaMin[j] = mBusVoiceQuotaMin[j + 1];
					mBusVoiceQuotaPriority[j] = mBusVoiceQuotaPriority[j + 1];
					mBusVoiceQuotaOrder[j] = mBusVoiceQuotaOrder[j + 1];
					mBusVoiceQuotaMixed[j] = mBusVoiceQuotaMixed[j + 1];
					mBusVoiceQuotaTicked[j] = mBusVoiceQuotaTicked[j + 1];
					mBusVoiceQuotaSatisfied[j] = mBusVoiceQuotaSatisfied[j + 1];
				}
				mBusVoiceQuotaCount--;
				continue;
			}
			i++;
		}
	}

	result Soloud::setBusVoiceQuota(handle aBusHandle, unsigned int aMinVoices, unsigned int aPriority)
	{
		if (aMinVoices == 0)
			return clearBusVoiceQuota(aBusHandle);

		lockAudioMutex_internal();

		pruneBusVoiceQuotas_internal();

		int idx = getVoiceFromHandle_internal(aBusHandle);
		if (idx < 0 || !isBusVoice_internal(mVoice[idx]))
		{
			unlockAudioMutex_internal();
			return INVALID_PARAMETER;
		}

		int q = findBusVoiceQuota_internal(aBusHandle);
		if (q < 0)
		{
			if (mBusVoiceQuotaCount >= BUS_VOICE_QUOTA_COUNT)
			{
				unlockAudioMutex_internal();
				return OUT_OF_MEMORY;
			}
			q = (int)mBusVoiceQuotaCount;
			mBusVoiceQuotaCount++;
			mBusVoiceQuotaHandle[q] = aBusHandle;
			mBusVoiceQuotaOrder[q] = mBusVoiceQuotaNextOrder++;
			mBusVoiceQuotaMixed[q] = 0;
			mBusVoiceQuotaTicked[q] = 0;
			mBusVoiceQuotaSatisfied[q] = false;
		}

		mBusVoiceQuotaMin[q] = aMinVoices;
		mBusVoiceQuotaPriority[q] = aPriority;
		mActiveVoiceDirty = true;

		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	result Soloud::clearBusVoiceQuota(handle aBusHandle)
	{
		lockAudioMutex_internal();
		int q = findBusVoiceQuota_internal(aBusHandle);
		if (q >= 0)
		{
			unsigned int i;
			for (i = (unsigned int)q; i + 1 < mBusVoiceQuotaCount; i++)
			{
				mBusVoiceQuotaHandle[i] = mBusVoiceQuotaHandle[i + 1];
				mBusVoiceQuotaMin[i] = mBusVoiceQuotaMin[i + 1];
				mBusVoiceQuotaPriority[i] = mBusVoiceQuotaPriority[i + 1];
				mBusVoiceQuotaOrder[i] = mBusVoiceQuotaOrder[i + 1];
				mBusVoiceQuotaMixed[i] = mBusVoiceQuotaMixed[i + 1];
				mBusVoiceQuotaTicked[i] = mBusVoiceQuotaTicked[i + 1];
				mBusVoiceQuotaSatisfied[i] = mBusVoiceQuotaSatisfied[i + 1];
			}
			mBusVoiceQuotaCount--;
			mActiveVoiceDirty = true;
		}
		unlockAudioMutex_internal();
		return SO_NO_ERROR;
	}

	void Soloud::updatePlanReport_internal()
	{
		mMixedVoiceCount = 0;
		mTickOnlyVoiceCount = 0;

		unsigned int i;
		for (i = 0; i < mActiveVoiceCount; i++)
		{
			AudioSourceInstance *voice = mVoice[mActiveVoice[i]];
			if (!voice)
				continue;
			if (isTickOnlyVoice_internal(voice))
				mTickOnlyVoiceCount++;
			else
				mMixedVoiceCount++;
		}

		for (i = 0; i < mBusVoiceQuotaCount; i++)
		{
			unsigned int mixed = 0;
			unsigned int ticked = 0;
			unsigned int j;
			for (j = 0; j < mActiveVoiceCount; j++)
			{
				AudioSourceInstance *voice = mVoice[mActiveVoice[j]];
				if (!voice || isBusVoice_internal(voice))
					continue;
				if (voice->mBusHandle != mBusVoiceQuotaHandle[i])
					continue;
				if (voice->mFlags & AudioSourceInstance::INAUDIBLE)
					ticked++;
				else
					mixed++;
			}
			mBusVoiceQuotaMixed[i] = mixed;
			mBusVoiceQuotaTicked[i] = ticked;
			mBusVoiceQuotaSatisfied[i] = mixed >= mBusVoiceQuotaMin[i];
		}
	}

	void Soloud::calcBusQuotaActiveVoices_internal()
	{
		// The quota list can contain handles whose bus has since been
		// stopped; clean those out before planning.
		pruneBusVoiceQuotas_internal();

		unsigned int i;

		// Plan flags for this pass. Fixed-size member; no allocation.
		memset(mVoicePlanFlag, 0, sizeof(mVoicePlanFlag));

		unsigned int *buses = mPlanBusList;
		unsigned int *musttick = mPlanMustTickList;
		unsigned int *audible = mPlanAudibleList;
		unsigned int buscount = 0;
		unsigned int musttickcount = 0;
		unsigned int audiblecount = 0;

		// A bus level only takes a slot if something underneath it can
		// actually make the plan. Empty/dead busses must not eat the budget.
		bool *busneeded = mPlanBusNeeded;
		memset(busneeded, 0, sizeof(bool) * VOICE_COUNT);

		// Gather candidates. Paused voices never take a slot. Voices whose
		// bus chain is stopped or paused cannot produce output and are left
		// out entirely.
		for (i = 0; i < mHighestVoice; i++)
		{
			AudioSourceInstance *voice = mVoice[i];
			if (!voice)
				continue;
			if (voice->mFlags & AudioSourceInstance::PAUSED)
				continue;
			if (!busChainRenderable_internal(this, voice->mBusHandle))
				continue;

			if (isBusVoice_internal(voice))
			{
				// Bus instances route the output of their children. One
				// active slot per bus level; shared through the plan.
				buses[buscount++] = i;
			}
			else if (voice->mFlags & AudioSourceInstance::INAUDIBLE_TICK)
			{
				// Must-tick sources keep their old priority. Whether they
				// are merely ticked or actually mixed depends on INAUDIBLE.
				musttick[musttickcount++] = i;
			}
			else if (voice->mFlags & AudioSourceInstance::INAUDIBLE)
			{
				// Inaudible without must-tick does not take a slot.
			}
			else
			{
				audible[audiblecount++] = i;
			}
		}

		// Mark every bus level used by a candidate that can reach the mixer.
		unsigned int c;
		for (c = 0; c < musttickcount; c++)
		{
			handle bus = mVoice[musttick[c]]->mBusHandle;
			int guard = 0;
			while (bus != 0 && guard++ <= (int)VOICE_COUNT)
			{
				int idx = getVoiceFromHandle_internal(bus);
				if (idx < 0)
					break;
				busneeded[idx] = true;
				bus = mVoice[idx]->mBusHandle;
			}
		}
		for (c = 0; c < audiblecount; c++)
		{
			handle bus = mVoice[audible[c]]->mBusHandle;
			int guard = 0;
			while (bus != 0 && guard++ <= (int)VOICE_COUNT)
			{
				int idx = getVoiceFromHandle_internal(bus);
				if (idx < 0)
					break;
				busneeded[idx] = true;
				bus = mVoice[idx]->mBusHandle;
			}
		}

		// Deterministic ordering: overall volume, descending, with the
		// (globally increasing) play index as a stable tie-breaker. Equal
		// volumes therefore always resolve the same way.
		std::sort(audible, audible + audiblecount, [this](unsigned int a, unsigned int b)
		{
			float va = mVoice[a]->mOverallVolume;
			float vb = mVoice[b]->mOverallVolume;
			if (va > vb)
				return true;
			if (va < vb)
				return false;
			if (mVoice[a]->mPlayIndex != mVoice[b]->mPlayIndex)
				return mVoice[a]->mPlayIndex < mVoice[b]->mPlayIndex;
			return a < b;
		});

		unsigned int budget = mMaxActiveVoices;
		unsigned int count = 0;

		// Bus levels first. A bus is only planned if its ancestors are already
		// in the plan, so a routed voice always has a complete chain. Only
		// busses that something needs are counted. Slot order is stable, and
		// outer buses are normally created before inner ones.
		bool progress = true;
		while (progress && count < budget)
		{
			progress = false;
			for (i = 0; i < buscount && count < budget; i++)
			{
				unsigned int v = buses[i];
				if (mVoicePlanFlag[v] || !busneeded[v])
					continue;
				if (!busChainPlanned_internal(this, mVoice[v]->mBusHandle))
					continue;
				mActiveVoice[count] = v;
				mVoicePlanFlag[v] = 1;
				count++;
				progress = true;
			}
		}

		// Must-tick sources keep the legacy planner's front-of-line priority;
		// only ones whose whole bus chain made it into the plan can actually
		// advance.
		for (i = 0; i < musttickcount && count < budget; i++)
		{
			unsigned int v = musttick[i];
			if (mVoicePlanFlag[v])
				continue;
			if (!busChainPlanned_internal(this, mVoice[v]->mBusHandle))
				continue;
			mActiveVoice[count] = v;
			mVoicePlanFlag[v] = 1;
			count++;
		}

		// Then satisfy the configured quotas. Higher priority first; equal
		// priorities are resolved in configuration order, which makes conflicts
		// explicit and stable.
		unsigned int *quotaorder = mPlanQuotaOrder;
		unsigned int quota_order_count = 0;
		for (i = 0; i < mBusVoiceQuotaCount; i++)
		{
			unsigned int pos = quota_order_count;
			while (pos > 0)
			{
				unsigned int prev = quotaorder[pos - 1];
				if (mBusVoiceQuotaPriority[prev] > mBusVoiceQuotaPriority[i] ||
					(mBusVoiceQuotaPriority[prev] == mBusVoiceQuotaPriority[i] &&
						mBusVoiceQuotaOrder[prev] <= mBusVoiceQuotaOrder[i]))
					break;
				quotaorder[pos] = prev;
				pos--;
			}
			quotaorder[pos] = i;
			quota_order_count++;
		}

		for (i = 0; i < quota_order_count && count < budget; i++)
		{
			unsigned int q = quotaorder[i];
			handle bus = mBusVoiceQuotaHandle[q];
			unsigned int quonum = mBusVoiceQuotaMin[q];
			unsigned int selected = 0;
			unsigned int j;

			// A quota cannot be served unless the bus itself is routable and
			// part of the plan. Otherwise the reserved children would be
			// selected but would never reach the mixer.
			int busidx = getVoiceFromHandle_internal(bus);
			if (busidx < 0 || !isBusVoice_internal(mVoice[busidx]) ||
				!mVoicePlanFlag[busidx])
				continue;

			// Children already planned (for example by a higher-priority quota,
			// or as must-tick) count towards this quota as well.
			for (j = 0; j < count; j++)
			{
				AudioSourceInstance *voice = mVoice[mActiveVoice[j]];
				if (voice && !isBusVoice_internal(voice) &&
					voice->mBusHandle == bus &&
					!(voice->mFlags & AudioSourceInstance::INAUDIBLE))
					selected++;
			}

			for (j = 0; j < audiblecount && count < budget && selected < quonum; j++)
			{
				unsigned int v = audible[j];
				if (mVoicePlanFlag[v])
					continue;
				if (mVoice[v]->mBusHandle != bus)
					continue;
				mActiveVoice[count] = v;
				mVoicePlanFlag[v] = 1;
				count++;
				selected++;
			}
		}

		// Fill the remaining slots with the loudest of the rest. A voice is
		// only eligible if its whole bus chain made it into the plan.
		for (i = 0; i < audiblecount && count < budget; i++)
		{
			unsigned int v = audible[i];
			if (mVoicePlanFlag[v])
				continue;
			if (!busChainPlanned_internal(this, mVoice[v]->mBusHandle))
				continue;
			mActiveVoice[count] = v;
			mVoicePlanFlag[v] = 1;
			count++;
		}

		mActiveVoiceCount = count;
		updatePlanReport_internal();
		mapResampleBuffers_internal();
	}

	unsigned int Soloud::getMixedVoiceCount()
	{
		unsigned int c;
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		c = mMixedVoiceCount;
		unlockAudioMutex_internal();
		return c;
	}

	unsigned int Soloud::getTickOnlyVoiceCount()
	{
		unsigned int c;
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		c = mTickOnlyVoiceCount;
		unlockAudioMutex_internal();
		return c;
	}

	unsigned int Soloud::getBusRenderedVoiceCount(handle aBusHandle)
	{
		unsigned int mixed = 0;
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		int idx = getVoiceFromHandle_internal(aBusHandle);
		if (idx >= 0 && isBusVoice_internal(mVoice[idx]))
		{
			unsigned int i;
			for (i = 0; i < mActiveVoiceCount; i++)
			{
				AudioSourceInstance *voice = mVoice[mActiveVoice[i]];
				if (voice && !isBusVoice_internal(voice) &&
					voice->mBusHandle == aBusHandle &&
					!(voice->mFlags & AudioSourceInstance::INAUDIBLE))
					mixed++;
			}
		}
		unlockAudioMutex_internal();
		return mixed;
	}

	unsigned int Soloud::getBusTickVoiceCount(handle aBusHandle)
	{
		unsigned int ticked = 0;
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		int idx = getVoiceFromHandle_internal(aBusHandle);
		if (idx >= 0 && isBusVoice_internal(mVoice[idx]))
		{
			unsigned int i;
			for (i = 0; i < mActiveVoiceCount; i++)
			{
				AudioSourceInstance *voice = mVoice[mActiveVoice[i]];
				if (voice && !isBusVoice_internal(voice) &&
					voice->mBusHandle == aBusHandle &&
					(voice->mFlags & AudioSourceInstance::INAUDIBLE))
					ticked++;
			}
		}
		unlockAudioMutex_internal();
		return ticked;
	}

	unsigned int Soloud::getBusVoiceQuotaRenderedCount(handle aBusHandle)
	{
		unsigned int value = 0;
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		int q = findBusVoiceQuota_internal(aBusHandle);
		if (q >= 0)
			value = mBusVoiceQuotaMixed[q];
		unlockAudioMutex_internal();
		return value;
	}

	unsigned int Soloud::getBusVoiceQuotaTickCount(handle aBusHandle)
	{
		unsigned int value = 0;
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		int q = findBusVoiceQuota_internal(aBusHandle);
		if (q >= 0)
			value = mBusVoiceQuotaTicked[q];
		unlockAudioMutex_internal();
		return value;
	}

	bool Soloud::getBusVoiceQuotaSatisfied(handle aBusHandle)
	{
		bool value = false;
		lockAudioMutex_internal();
		if (mActiveVoiceDirty)
			calcActiveVoices_internal();
		int q = findBusVoiceQuota_internal(aBusHandle);
		if (q >= 0)
			value = mBusVoiceQuotaSatisfied[q];
		unlockAudioMutex_internal();
		return value;
	}
};

