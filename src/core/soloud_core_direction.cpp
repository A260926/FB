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

   2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.

   3. This notice may not be removed or altered from any source
   distribution.
*/

#include "soloud_internal.h"
#include "soloud_wavstream.h"

// Bidirectional WavStream transport control.
//
// The default playback pipeline is left untouched: only the first successful
// setWavStreamDirection() call flips a voice onto the bidirectional coordinate
// mixer implemented by WavStreamInstance. Every unsupported handle, source or
// configuration returns INVALID_PARAMETER without changing playback state.

namespace SoLoud
{
	result Soloud::setWavStreamDirection(handle aVoiceHandle, int aDirection)
	{
		if (aDirection != 1 && aDirection != -1)
			return INVALID_PARAMETER;

		// Voice group handles are never single voices.
		if ((aVoiceHandle & 0xfffff000) == 0xfffff000)
			return INVALID_PARAMETER;

		lockAudioMutex_internal();

		int ch = getVoiceFromHandle_internal(aVoiceHandle);
		if (ch == -1 || mVoice[ch] == 0)
		{
			unlockAudioMutex_internal();
			return INVALID_PARAMETER;
		}

		AudioSourceInstance *voice = mVoice[ch];

		// Only voices directly on the root mixer are eligible.
		if (voice->mBusHandle != 0)
		{
			unlockAudioMutex_internal();
			return INVALID_PARAMETER;
		}

		// Looping voices keep the legacy (forward-only) behaviour.
		if (voice->mFlags & AudioSourceInstance::LOOPING)
		{
			unlockAudioMutex_internal();
			return INVALID_PARAMETER;
		}

		// 3D-processed voices rely on doppler/attenuation handled elsewhere.
		if (voice->mFlags & AudioSourceInstance::PROCESS_3D)
		{
			unlockAudioMutex_internal();
			return INVALID_PARAMETER;
		}

		// Voices with any live filter keep the legacy filter chain.
		for (unsigned int f = 0; f < FILTERS_PER_STREAM; f++)
		{
			if (voice->mFilter[f] != 0)
			{
				unlockAudioMutex_internal();
				return INVALID_PARAMETER;
			}
		}

		// The virtual rejects anything other than an eligible PCM WavStream
		// (unsupported codec, channel count, ...). The base implementation
		// rejects all other audio source types.
		result res = voice->setWavDirection(aDirection);

		unlockAudioMutex_internal();
		return res;
	}
};
