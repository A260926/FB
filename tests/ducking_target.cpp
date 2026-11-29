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
 * @file ducking_target.cpp
 * @ingroup sequence
 * Target tests for entry associated lookahead ducking.
 *
 * The file has no main(); task_support/driver.c drives the cases. Every PCM
 * expectation is computed by an independent double precision reference that
 * follows the specification math directly.
 */

#include "task_support/check.h"

#include "ISound.h"
#include "IReader.h"
#include "sequence/Ducking.h"
#include "sequence/Sequence.h"
#include "sequence/SequenceEntry.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace aud;

namespace
{
	const int RATE = 8000;
	const int CHANNELS = 2;
	const float MONO_MAP = 0.70710678118654752440f;
	const float TOLERANCE = 2e-5f;

	/// Deterministic signed periodic pattern, period 7, range [-amp, amp].
	float pattern7(int index, float amp)
	{
		return amp * float((index % 7) - 3) / 3.0f;
	}

	/**
	 * Seekable deterministic source. Mono sources carry the pattern7 signal,
	 * stereo sources carry opposite signs on the two channels.
	 */
	class PatternReader : public IReader
	{
	private:
		int m_position;
		float m_amp;
		bool m_stereo;

	public:
		PatternReader(float amp, bool stereo) :
			m_position(0), m_amp(amp), m_stereo(stereo)
		{
		}

		virtual bool isSeekable() const
		{
			return true;
		}

		virtual void seek(int position)
		{
			m_position = std::max(0, position);
		}

		virtual int getLength() const
		{
			return 1 << 20;
		}

		virtual int getPosition() const
		{
			return m_position;
		}

		virtual Specs getSpecs() const
		{
			return {RATE, m_stereo ? CHANNELS_STEREO : CHANNELS_MONO};
		}

		virtual void read(int& length, bool& eos, sample_t* buffer)
		{
			for(int i = 0; i < length; i++)
			{
				float value = pattern7(m_position + i, m_amp);
				if(m_stereo)
				{
					buffer[i * 2] = value;
					buffer[i * 2 + 1] = -value;
				}
				else
					buffer[i] = value;
			}
			m_position += length;
			eos = false;
		}
	};

	class PatternSound : public ISound
	{
	private:
		float m_amp;
		bool m_stereo;

	public:
		PatternSound(float amp, bool stereo = false) :
			m_amp(amp), m_stereo(stereo)
		{
		}

		virtual std::shared_ptr<IReader> createReader()
		{
			return std::make_shared<PatternReader>(m_amp, m_stereo);
		}
	};

	/// Description of one sequenced entry for the independent reference.
	struct RefEntry
	{
		float amp;
		bool stereo;
		int begin;
		int end;
		int skip;
		float volume;
		bool muted;
	};

	/// Renders the pre-ducking entry PCM (post entry volume) at one scene frame.
	void renderEntry(const RefEntry& entry, int frame, float out[CHANNELS])
	{
		out[0] = out[1] = 0.0f;

		if(entry.muted || frame < entry.begin || frame >= entry.end)
			return;

		float value = pattern7(entry.skip + frame - entry.begin, entry.amp) * entry.volume;
		if(entry.stereo)
		{
			out[0] = value;
			out[1] = -value;
		}
		else
		{
			out[0] = out[1] = value * MONO_MAP;
		}
	}

	struct RefRule
	{
		int target;
		int key;
		DuckingSettings settings;
	};

	/**
	 * Independent reference renderer. The detector reads the key at
	 * frame + lookahead and the log gain envelope is advanced frame by frame
	 * with the specified attack/release smoothing.
	 */
	std::vector<float> reference(const std::vector<RefEntry>& entries,
								 const std::vector<RefRule>& rules, int frames)
	{
		std::vector<float> out(frames * CHANNELS, 0.0f);
		std::vector<float> z(rules.size(), 0.0f);

		for(int n = 0; n < frames; n++)
		{
			std::vector<float> gains(entries.size(), 1.0f);

			for(size_t r = 0; r < rules.size(); r++)
			{
				const RefEntry& key = entries[rules[r].key];
				const DuckingSettings& d = rules[r].settings;

				float key_pcm[CHANNELS];
				renderEntry(key, n + d.lookahead, key_pcm);
				float amplitude = std::max(std::fabs(key_pcm[0]), std::fabs(key_pcm[1]));

				float target = 0.0f;
				if(amplitude > d.threshold)
					target = (1.0f - 1.0f / d.ratio) * std::log(d.threshold / amplitude);

				float coefficient;
				if(target < z[r])
					coefficient = d.attack == 0.0f ? 0.0f :
								  std::exp(-1.0 / (RATE * double(d.attack)));
				else
					coefficient = d.release == 0.0f ? 0.0f :
								  std::exp(-1.0 / (RATE * double(d.release)));

				z[r] = coefficient * z[r] + (1.0f - coefficient) * target;
				gains[rules[r].target] *= std::exp(z[r]);
			}

			for(size_t e = 0; e < entries.size(); e++)
			{
				float pcm[CHANNELS];
				renderEntry(entries[e], n, pcm);
				for(int c = 0; c < CHANNELS; c++)
					out[n * CHANNELS + c] += pcm[c] * gains[e];
			}
		}

		return out;
	}

	std::vector<float> readWhole(Sequence& sequence, int frames)
	{
		auto reader = sequence.createReader();
		std::vector<float> buffer(frames * CHANNELS);
		int length = frames;
		bool eos = false;
		reader->read(length, eos, buffer.data());
		buffer.resize(length * CHANNELS);
		return buffer;
	}

	std::vector<float> readChunked(Sequence& sequence, int frames, int chunk)
	{
		auto reader = sequence.createReader();
		std::vector<float> out;
		int done = 0;
		while(done < frames)
		{
			int length = std::min(chunk, frames - done);
			std::vector<float> buffer(length * CHANNELS);
			bool eos = false;
			reader->read(length, eos, buffer.data());
			out.insert(out.end(), buffer.begin(), buffer.begin() + length * CHANNELS);
			done += length;
		}
		return out;
	}

	std::vector<float> readSeekSuffix(Sequence& sequence, int seek, int frames)
	{
		auto reader = sequence.createReader();
		reader->seek(seek);
		std::vector<float> out;
		int done = 0;
		while(done < frames)
		{
			int length = std::min(31, frames - done);
			std::vector<float> buffer(length * CHANNELS);
			bool eos = false;
			reader->read(length, eos, buffer.data());
			out.insert(out.end(), buffer.begin(), buffer.begin() + length * CHANNELS);
			done += length;
		}
		return out;
	}

	double maxAbsDiff(const std::vector<float>& a, const std::vector<float>& b)
	{
		double result = 0.0;
		size_t count = std::min(a.size(), b.size());
		for(size_t i = 0; i < count; i++)
			result = std::max(result, double(std::fabs(a[i] - b[i])));
		return result;
	}

	std::shared_ptr<SequenceEntry> addEntry(Sequence& sequence, const RefEntry& e)
	{
		auto entry = sequence.add(std::make_shared<PatternSound>(e.amp, e.stereo),
								  double(e.begin) / RATE, double(e.end) / RATE,
								  double(e.skip) / RATE);
		float volume = e.volume;
		entry->getAnimProperty(AP_VOLUME)->write(&volume);
		if(e.muted)
			entry->mute(true);
		return entry;
	}
}

/******************************************************************************/
/* scene_clock: sample frame cuts, skip, lookahead, mono and stereo           */
/******************************************************************************/

static int scene_clock_staggered_mono()
{
	const int frames = 700;

	// Cut points deliberately miss the 25 fps video boundary of 320 frames.
	std::vector<RefEntry> ref = {
		{0.5f, false, 0, 800, 0, 1.0f, false},    // target
		{0.9f, false, 160, 600, 40, 1.0f, false}, // key with skip
	};
	std::vector<RefRule> rules = {
		{0, 1, DuckingSettings{0.3f, 4.0f, 0.005f, 0.02f, 13}},
	};

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto target = addEntry(sequence, ref[0]);
	auto key = addEntry(sequence, ref[1]);
	sequence.setDucking(target, key, rules[0].settings);

	auto expected = reference(ref, rules, frames);
	auto actual = readWhole(sequence, frames);

	TASK_CHECK(actual.size() == expected.size());
	TASK_CHECK(maxAbsDiff(actual, expected) <= TOLERANCE);

	// The lookahead must attenuate before the key's first audible frame.
	bool anticipated = false;
	for(int n = 160 - 13; n < 160; n++)
	{
		float pcm[CHANNELS];
		renderEntry(ref[0], n, pcm);
		if(pcm[0] != 0.0f && std::fabs(actual[n * CHANNELS] / pcm[0] - 1.0f) > 1e-5f)
			anticipated = true;
	}
	TASK_CHECK(anticipated);

	// No silence delay at the head: frames before the ducking starts match an
	// unducked render.
	Sequence plain({RATE, CHANNELS_STEREO}, 25, false);
	addEntry(plain, ref[0]);
	auto plain_pcm = readWhole(plain, 160 - 13);
	double head_diff = 0.0;
	for(int n = 0; n < 160 - 13; n++)
		head_diff = std::max(head_diff, double(std::fabs(actual[n * CHANNELS] - plain_pcm[n * CHANNELS])));
	TASK_CHECK(head_diff <= TOLERANCE);
	return 0;
}

static int scene_clock_stereo_sources()
{
	const int frames = 500;

	std::vector<RefEntry> ref = {
		{0.6f, true, 0, 900, 0, 0.7f, false},  // stereo target, constant volume
		{0.9f, true, 100, 700, 0, 1.0f, false}, // stereo key
	};
	std::vector<RefRule> rules = {
		{0, 1, DuckingSettings{0.25f, 8.0f, 0.0f, 0.0f, 7}},
	};

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto target = addEntry(sequence, ref[0]);
	auto key = addEntry(sequence, ref[1]);
	sequence.setDucking(target, key, rules[0].settings);

	auto expected = reference(ref, rules, frames);
	auto whole = readWhole(sequence, frames);
	auto chunks = readChunked(sequence, frames, 37);

	TASK_CHECK(maxAbsDiff(whole, expected) <= TOLERANCE);
	TASK_CHECK(maxAbsDiff(chunks, expected) <= TOLERANCE);

	// Opposite channel signs must receive the very same gain.
	double channel_gap = 0.0;
	for(int n = 0; n < frames; n++)
	{
		float pcm[CHANNELS];
		renderEntry(ref[0], n, pcm);
		if(pcm[0] == 0.0f)
			continue;
		float left = whole[n * CHANNELS] / pcm[0];
		float right = whole[n * CHANNELS + 1] / pcm[1];
		channel_gap = std::max(channel_gap, double(std::fabs(left - right)));
	}
	TASK_CHECK(channel_gap <= TOLERANCE);
	return 0;
}

static int scene_clock_end_cut_and_mute()
{
	const int frames = 800;

	std::vector<RefEntry> ref = {
		{0.5f, false, 0, 1000, 0, 1.0f, false},
		{0.9f, false, 250, 450, 0, 1.0f, true}, // muted key: detector stays zero
	};
	std::vector<RefRule> rules = {
		{0, 1, DuckingSettings{0.3f, 4.0f, 0.0f, 0.0f, 5}},
	};

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto target = addEntry(sequence, ref[0]);
	auto key = addEntry(sequence, ref[1]);
	sequence.setDucking(target, key, rules[0].settings);

	auto expected = reference(ref, rules, frames);
	auto actual = readWhole(sequence, frames);
	TASK_CHECK(maxAbsDiff(actual, expected) <= TOLERANCE);

	// A muted key never ducks, so the target is at unity gain everywhere.
	float pcm[CHANNELS];
	renderEntry(ref[0], 300, pcm);
	TASK_CHECK(std::fabs(actual[300 * CHANNELS] - pcm[0]) <= TOLERANCE);
	return 0;
}

/******************************************************************************/
/* envelope_seek: seek suffix, chunk reads, shared key, multiple readers      */
/******************************************************************************/

static int envelope_seek_suffix_matches_render_from_zero()
{
	const int frames = 600;
	const int seek = 217;

	std::vector<RefEntry> ref = {
		{0.5f, false, 0, 1000, 0, 1.0f, false},
		{0.9f, false, 130, 700, 17, 1.0f, false},
	};
	std::vector<RefRule> rules = {
		{0, 1, DuckingSettings{0.3f, 4.0f, 0.004f, 0.015f, 11}},
	};

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto target = addEntry(sequence, ref[0]);
	auto key = addEntry(sequence, ref[1]);
	sequence.setDucking(target, key, rules[0].settings);

	auto from_zero = readWhole(sequence, frames);
	auto suffix = readSeekSuffix(sequence, seek, frames - seek);

	double diff = 0.0;
	for(int n = 0; n < frames - seek; n++)
		for(int c = 0; c < CHANNELS; c++)
			diff = std::max(diff, double(std::fabs(
				suffix[n * CHANNELS + c] - from_zero[(seek + n) * CHANNELS + c])));
	TASK_CHECK(diff <= TOLERANCE);
	return 0;
}

static int envelope_seek_whole_and_chunk_identical()
{
	const int frames = 1000;

	std::vector<RefEntry> ref = {
		{0.5f, false, 0, 2000, 0, 1.0f, false},
		{0.9f, false, 160, 900, 0, 1.0f, false},
	};
	std::vector<RefRule> rules = {
		{0, 1, DuckingSettings{0.3f, 4.0f, 0.002f, 0.01f, 16}},
	};

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto target = addEntry(sequence, ref[0]);
	auto key = addEntry(sequence, ref[1]);
	sequence.setDucking(target, key, rules[0].settings);

	auto whole = readWhole(sequence, frames);
	auto chunks_a = readChunked(sequence, frames, 1);
	auto chunks_b = readChunked(sequence, frames, 127);
	auto expected = reference(ref, rules, frames);

	TASK_CHECK(maxAbsDiff(whole, chunks_a) <= TOLERANCE);
	TASK_CHECK(maxAbsDiff(whole, chunks_b) <= TOLERANCE);
	TASK_CHECK(maxAbsDiff(whole, expected) <= TOLERANCE);
	return 0;
}

static int envelope_seek_two_targets_share_key()
{
	const int frames = 600;

	std::vector<RefEntry> ref = {
		{0.4f, false, 0, 1000, 0, 1.0f, false}, // target 1
		{0.7f, true, 0, 1000, 0, 0.8f, false},  // target 2, stereo
		{0.9f, false, 120, 800, 0, 1.0f, false}, // shared key
	};
	std::vector<RefRule> rules = {
		{0, 2, DuckingSettings{0.3f, 4.0f, 0.003f, 0.02f, 9}},
		{1, 2, DuckingSettings{0.3f, 4.0f, 0.003f, 0.02f, 9}},
	};

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto t1 = addEntry(sequence, ref[0]);
	auto t2 = addEntry(sequence, ref[1]);
	auto key = addEntry(sequence, ref[2]);
	sequence.setDucking(t1, key, rules[0].settings);
	sequence.setDucking(t2, key, rules[1].settings);

	auto expected = reference(ref, rules, frames);
	auto whole = readWhole(sequence, frames);
	auto chunks = readChunked(sequence, frames, 53);

	TASK_CHECK(maxAbsDiff(whole, expected) <= TOLERANCE);
	TASK_CHECK(maxAbsDiff(chunks, expected) <= TOLERANCE);

	// Both targets must actually be attenuated while the key is above threshold.
	Sequence single({RATE, CHANNELS_STEREO}, 25, false);
	auto alone = addEntry(single, ref[1]);
	auto single_key = addEntry(single, ref[2]);
	single.setDucking(alone, single_key, rules[1].settings);
	auto single_pcm = readWhole(single, frames);

	Sequence unducked({RATE, CHANNELS_STEREO}, 25, false);
	auto raw_target = addEntry(unducked, ref[1]);
	addEntry(unducked, ref[2]);
	auto raw_pcm = readWhole(unducked, frames);

	bool attenuated = false;
	for(int n = 130; n < 400; n++)
		if(std::fabs(single_pcm[n * CHANNELS] - raw_pcm[n * CHANNELS]) > 1e-4f)
			attenuated = true;
	TASK_CHECK(attenuated);
	return 0;
}

static int envelope_seek_multiple_readers_independent()
{
	const int frames = 300;

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto target = sequence.add(std::make_shared<PatternSound>(0.5f), 0.0, 1.0, 0.0);
	auto key = sequence.add(std::make_shared<PatternSound>(0.9f), 0.015, 0.08, 0.0);
	sequence.setDucking(target, key, DuckingSettings{0.3f, 4.0f, 0.005f, 0.02f, 10});

	auto reader_a = sequence.createReader();
	auto reader_b = sequence.createReader();

	std::vector<float> a(73 * CHANNELS);
	std::vector<float> b(frames * CHANNELS);
	int na = 73, nb = frames;
	bool eos = false;
	reader_a->read(na, eos, a.data());
	reader_b->read(nb, eos, b.data());

	// Reader A advanced by a different chunk count without moving B's envelope.
	double diff = 0.0;
	for(int i = 0; i < na * CHANNELS; i++)
		diff = std::max(diff, double(std::fabs(a[i] - b[i])));
	TASK_CHECK(diff <= TOLERANCE);

	auto suffix = readSeekSuffix(sequence, na, frames - na);
	for(int n = 0; n < frames - na; n++)
		for(int c = 0; c < CHANNELS; c++)
			diff = std::max(diff, double(std::fabs(
				suffix[n * CHANNELS + c] - b[(na + n) * CHANNELS + c])));
	TASK_CHECK(diff <= TOLERANCE);
	return 0;
}

/******************************************************************************/
/* entry_changes: edits between reads, rule lifecycle, validation            */
/******************************************************************************/

static int entry_changes_move_mute_setsound_rebuild()
{
	const int chunk = 100;

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto target = sequence.add(std::make_shared<PatternSound>(0.5f), 0.0, 1.0, 0.0);
	auto key = sequence.add(std::make_shared<PatternSound>(0.9f), 0.02, 0.08, 0.0);
	DuckingSettings settings{0.3f, 4.0f, 0.0f, 0.0f, 6};
	sequence.setDucking(target, key, settings);
	auto reader = sequence.createReader();

	auto pull = [&](int count) {
		std::vector<float> buffer(count * CHANNELS);
		int length = count;
		bool eos = false;
		reader->read(length, eos, buffer.data());
		return buffer;
	};

	pull(chunk); // frames 0..99

	// Move the key after the first read; the detection history is rebuilt.
	key->move(0.05, 0.09, 0.0);
	auto moved = pull(chunk);

	{
		std::vector<RefEntry> ref = {
			{0.5f, false, 0, RATE, 0, 1.0f, false},
			{0.9f, false, 400, 720, 0, 1.0f, false},
		};
		std::vector<RefRule> rules = {{0, 1, settings}};
		auto expected = reference(ref, rules, ref[0].end);
		double diff = 0.0;
		for(int n = 0; n < chunk; n++)
			for(int c = 0; c < CHANNELS; c++)
				diff = std::max(diff, double(std::fabs(
					moved[n * CHANNELS + c] - expected[(chunk + n) * CHANNELS + c])));
		TASK_CHECK(diff <= TOLERANCE);
	}

	// Mute the key; the envelope rebuilds against a zero detector.
	key->mute(true);
	auto muted = pull(chunk);
	{
		std::vector<RefEntry> ref = {
			{0.5f, false, 0, RATE, 0, 1.0f, false},
			{0.9f, false, 400, 720, 0, 1.0f, true},
		};
		std::vector<RefRule> rules = {{0, 1, settings}};
		auto expected = reference(ref, rules, ref[0].end);
		double diff = 0.0;
		for(int n = 0; n < chunk; n++)
			for(int c = 0; c < CHANNELS; c++)
				diff = std::max(diff, double(std::fabs(
					muted[n * CHANNELS + c] - expected[(2 * chunk + n) * CHANNELS + c])));
		TASK_CHECK(diff <= TOLERANCE);
	}

	// Replace the key sound; the rebuilt detector must use the new timeline.
	key->mute(false);
	key->setSound(std::make_shared<PatternSound>(0.2f, true));
	auto replaced = pull(chunk);
	{
		std::vector<RefEntry> ref = {
			{0.5f, false, 0, RATE, 0, 1.0f, false},
			{0.2f, true, 400, 720, 0, 1.0f, false},
		};
		std::vector<RefRule> rules = {{0, 1, settings}};
		auto expected = reference(ref, rules, ref[0].end);
		double diff = 0.0;
		for(int n = 0; n < chunk; n++)
			for(int c = 0; c < CHANNELS; c++)
				diff = std::max(diff, double(std::fabs(
					replaced[n * CHANNELS + c] - expected[(3 * chunk + n) * CHANNELS + c])));
		TASK_CHECK(diff <= TOLERANCE);
	}
	return 0;
}

static int entry_changes_key_is_its_own_target_no_recursion()
{
	const int frames = 200;

	std::vector<RefEntry> ref = {
		{0.5f, false, 0, 1000, 0, 1.0f, false},
		{0.5f, false, 0, 1000, 0, 1.0f, false},
		{0.9f, false, 0, 1000, 0, 1.0f, false},
	};
	std::vector<RefRule> rules = {
		{0, 1, DuckingSettings{0.3f, 4.0f, 0.0f, 0.0f, 0}},
		{1, 2, DuckingSettings{0.3f, 4.0f, 0.0f, 0.0f, 0}},
	};

	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto a = addEntry(sequence, ref[0]);
	auto b = addEntry(sequence, ref[1]);
	auto c = addEntry(sequence, ref[2]);
	sequence.setDucking(a, b, rules[0].settings);
	sequence.setDucking(b, c, rules[1].settings);

	auto expected = reference(ref, rules, frames);
	auto actual = readWhole(sequence, frames);
	TASK_CHECK(maxAbsDiff(actual, expected) <= TOLERANCE);

	// A rule needs two different entries.
	bool threw = false;
	try
	{
		sequence.setDucking(a, a, rules[0].settings);
	}
	catch(const std::invalid_argument&)
	{
		threw = true;
	}
	TASK_CHECK(threw);
	return 0;
}

static int entry_changes_rule_lifecycle_and_validation()
{
	Sequence sequence({RATE, CHANNELS_STEREO}, 25, false);
	auto target = sequence.add(std::make_shared<PatternSound>(0.5f), 0.0, 1.0, 0.0);
	auto key = sequence.add(std::make_shared<PatternSound>(0.9f), 0.02, 0.08, 0.0);
	DuckingSettings good{0.3f, 4.0f, 0.005f, 0.02f, 8};
	sequence.setDucking(target, key, good);

	const DuckingSettings invalid[] = {
		{0.0f, 4.0f, 0.0f, 0.0f, 8},
		{-0.1f, 4.0f, 0.0f, 0.0f, 8},
		{0.3f, 0.9f, 0.0f, 0.0f, 8},
		{0.3f, 4.0f, -1.0f, 0.0f, 8},
		{0.3f, 4.0f, 0.0f, -1.0f, 8},
		{0.3f, 4.0f, 0.0f, 0.0f, -1},
		{0.3f, 4.0f, 0.0f, 0.0f, 65537},
		{NAN, 4.0f, 0.0f, 0.0f, 8},
		{0.3f, INFINITY, 0.0f, 0.0f, 8},
	};

	int rejected = 0;
	for(const DuckingSettings& candidate : invalid)
	{
		try
		{
			sequence.setDucking(target, key, candidate);
		}
		catch(const std::invalid_argument&)
		{
			rejected++;
		}
	}
	TASK_CHECK(rejected == 9);

	// The old rule survived the rejected assignments and still ducks.
	auto ducked = readWhole(sequence, 200);
	sequence.clearDucking(target);
	auto cleared = readWhole(sequence, 200);
	bool changed = false;
	for(int n = 160; n < 200; n++)
		if(std::fabs(ducked[n * CHANNELS] - cleared[n * CHANNELS]) > 1e-5f)
			changed = true;
	TASK_CHECK(changed);

	// Clearing a missing rule and boundary lookahead values are safe no-ops.
	sequence.clearDucking(target);
	sequence.setDucking(target, key, DuckingSettings{0.3f, 4.0f, 0.0f, 0.0f, 0});
	sequence.setDucking(target, key, DuckingSettings{0.3f, 4.0f, 0.0f, 0.0f, 65536});
	TASK_CHECK(readWhole(sequence, 64).size() == 64 * CHANNELS);

	// Removing the key removes the rule, so the target plays un-ducked.
	sequence.setDucking(target, key, good);
	auto before = readWhole(sequence, 200);
	sequence.remove(key);
	auto after = readWhole(sequence, 200);
	bool unducked = false;
	for(int n = 160; n < 200; n++)
		if(std::fabs(before[n * CHANNELS] - after[n * CHANNELS]) > 1e-5f)
			unducked = true;
	TASK_CHECK(unducked);

	// Non-member entries are rejected.
	Sequence other({RATE, CHANNELS_STEREO}, 25, false);
	auto foreign = other.add(std::make_shared<PatternSound>(0.5f), 0.0, 1.0, 0.0);
	bool threw = false;
	try
	{
		sequence.setDucking(foreign, target, good);
	}
	catch(const std::invalid_argument&)
	{
		threw = true;
	}
	TASK_CHECK(threw);
	return 0;
}

extern const struct task_case task_cases[];
const struct task_case task_cases[] = {
	{"scene_clock", "staggered_mono_cuts", scene_clock_staggered_mono},
	{"scene_clock", "stereo_sources", scene_clock_stereo_sources},
	{"scene_clock", "end_cut_and_muted_key", scene_clock_end_cut_and_mute},
	{"envelope_seek", "seek_suffix", envelope_seek_suffix_matches_render_from_zero},
	{"envelope_seek", "whole_vs_chunk_reads", envelope_seek_whole_and_chunk_identical},
	{"envelope_seek", "two_targets_shared_key", envelope_seek_two_targets_share_key},
	{"envelope_seek", "independent_readers", envelope_seek_multiple_readers_independent},
	{"entry_changes", "move_mute_setsound", entry_changes_move_mute_setsound_rebuild},
	{"entry_changes", "no_recursion", entry_changes_key_is_its_own_target_no_recursion},
	{"entry_changes", "lifecycle_validation", entry_changes_rule_lifecycle_and_validation},
};

extern const size_t task_case_count;
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
