/*******************************************************************************
 * Copyright 2009-2016 Jörg Müller
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 ******************************************************************************/

/**
 * @file ducking.cpp
 * @ingroup examples
 *
 * Soundcard free lookahead ducking example.
 *
 * The example generates its own deterministic sources, builds a Sequence with
 * a music entry (the ducking target) and a narration entry (the detector key),
 * attaches a ducking rule with Sequence::setDucking and writes the rendered
 * scene as interleaved stereo 32 bit float raw PCM to the file given as the
 * only command line argument. No audio device is opened.
 *
 * Detection sampling position:
 * For every output frame n the detector measures the key entry's pre-ducking
 * PCM at the scene frame n + lookahead, so the target gain already moves
 * lookahead frames before a loud key passage is heard. The lookahead only
 * shifts the gain envelope; the rendered scene keeps its length and the key
 * is never played early. Samples outside of the key's [begin, end) range,
 * including its skip offset, read as zero.
 *
 * Positioning cost:
 * The sample accurate ducking path renders entries itself and therefore only
 * supports relative sources with the default panning, fixed pitch 1, frame
 * aligned begin/end/skip and a constant entry volume. Entries using absolute
 * 3D positioning, animated panning or pitch keep going through the software
 * mixing device, which quantizes parameter updates to video frame boundaries
 * and cannot feed the per sample detector; such entries simply cannot be used
 * as a ducking key or target. Each rule keeps independent key and target
 * renderers, so the per frame rendering cost grows linearly with the number of
 * rules, while the buffered PCM stays bounded by the lookahead and fixed work
 * buffers and never grows with playback duration.
 */

#include "ISound.h"
#include "IReader.h"
#include "sequence/Ducking.h"
#include "sequence/Sequence.h"
#include "sequence/SequenceEntry.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <memory>
#include <vector>

using namespace aud;

namespace
{
	const int RATE = 48000;
	const int FRAMES = 512;

	/// Deterministic finite length source with a signed, bounded waveform.
	class GeneratedReader : public IReader
	{
	private:
		int m_position;
		float m_amplitude;
		int m_period;

	public:
		GeneratedReader(float amplitude, int period) :
			m_position(0), m_amplitude(amplitude), m_period(period)
		{
		}

		virtual bool isSeekable() const
		{
			return true;
		}

		virtual void seek(int position)
		{
			m_position = position < 0 ? 0 : position;
		}

		virtual int getLength() const
		{
			return FRAMES;
		}

		virtual int getPosition() const
		{
			return m_position;
		}

		virtual Specs getSpecs() const
		{
			return {RATE, CHANNELS_MONO};
		}

		virtual void read(int& length, bool& eos, sample_t* buffer)
		{
			int available = std::max(0, FRAMES - m_position);
			length = std::min(length, available);

			for(int i = 0; i < length; i++)
			{
				int index = m_position + i;
				float phase = 2.0f * float(M_PI) * (index % m_period) / m_period;
				// Two incommensurate periods keep the signal deterministic but
				// non-constant, with both positive and negative samples.
				buffer[i] = m_amplitude * (0.75f * std::sin(phase) +
										   0.25f * std::sin(3.0f * phase + 0.7f));
			}

			m_position += length;
			eos = m_position >= FRAMES;
		}
	};

	class GeneratedSound : public ISound
	{
	private:
		float m_amplitude;
		int m_period;

	public:
		GeneratedSound(float amplitude, int period) :
			m_amplitude(amplitude), m_period(period)
		{
		}

		virtual std::shared_ptr<IReader> createReader()
		{
			return std::make_shared<GeneratedReader>(m_amplitude, m_period);
		}
	};
}

int main(int argc, char* argv[])
{
	if(argc != 2)
	{
		std::fprintf(stderr, "usage: %s output.f32\n", argv[0]);
		return 2;
	}

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);

	// Constant bed of music for the whole clip.
	auto music = sequence.add(std::make_shared<GeneratedSound>(0.6f, 64),
							  0.0, double(FRAMES) / RATE, 0.0);

	// Loud narration in the middle of the clip drives the detector.
	auto narration = sequence.add(std::make_shared<GeneratedSound>(0.9f, 17),
								  double(FRAMES / 4) / RATE,
								  double(3 * FRAMES / 4) / RATE, 0.0);

	DuckingSettings settings;
	settings.threshold = 0.25f;
	settings.ratio = 6.0f;
	settings.attack = 0.005f;
	settings.release = 0.08f;
	settings.lookahead = 24; // output frames, about half a millisecond
	sequence.setDucking(music, narration, settings);

	auto reader = sequence.createReader();
	std::vector<float> pcm(FRAMES * 2);
	int length = FRAMES;
	bool eos = false;
	reader->read(length, eos, pcm.data());
	pcm.resize(length * 2);

	std::ofstream output(argv[1], std::ios::binary | std::ios::trunc);
	if(!output)
	{
		std::fprintf(stderr, "cannot open %s\n", argv[1]);
		return 3;
	}
	output.write(reinterpret_cast<const char*>(pcm.data()),
				 std::streamsize(pcm.size() * sizeof(float)));

	if(!output)
	{
		std::fprintf(stderr, "write failed\n");
		return 4;
	}

	std::printf("wrote %d stereo frames of raw f32 PCM to %s\n", length, argv[1]);
	return 0;
}
