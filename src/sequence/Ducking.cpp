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

#include "DuckingInternal.h"
#include "Exception.h"
#include "ISound.h"
#include "fx/PitchReader.h"
#include "respec/ChannelMapperReader.h"
#include "respec/LinearResampleReader.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

AUD_NAMESPACE_BEGIN

namespace
{
	/**
	 * The rendered timeline of one sequenced entry, independent of the read
	 * device used for the audible mix. Sample positions are scene output
	 * frames, samples outside of [begin, end) read as zero.
	 */
	class DuckingEntryReader : public IReader
	{
	private:
		std::shared_ptr<IReader> m_reader;
		int m_begin;
		int m_skip;
		int m_end;
		int m_position;
		int m_channels;
		float m_volume;
		bool m_muted;

		// delete copy constructor and operator=
		DuckingEntryReader(const DuckingEntryReader&) = delete;
		DuckingEntryReader& operator=(const DuckingEntryReader&) = delete;

	public:
		DuckingEntryReader(std::shared_ptr<IReader> reader, int begin, int skip, int end,
						   float volume, bool muted, int channels) :
			m_reader(reader),
			m_begin(begin),
			m_skip(skip),
			m_end(end),
			m_position(0),
			m_channels(channels),
			m_volume(volume),
			m_muted(muted)
		{
		}

		virtual bool isSeekable() const
		{
			return true;
		}

		virtual void seek(int position)
		{
			if(position < 0)
				return;

			m_position = position;

			if(position >= m_begin && position < m_end)
				m_reader->seek(m_skip + position - m_begin);
		}

		virtual int getLength() const
		{
			return -1;
		}

		virtual int getPosition() const
		{
			return m_position;
		}

		virtual Specs getSpecs() const
		{
			return m_reader->getSpecs();
		}

		virtual void read(int& length, bool& eos, sample_t* buffer)
		{
			eos = false;

			int requested = length;
			std::fill(buffer, buffer + requested * m_channels, 0.0f);

			int start = std::max(m_position, m_begin);
			int stop = std::min(m_position + requested, m_end);

			if(start < stop)
			{
				// Absolute seeking keeps block and whole reads sample identical.
				m_reader->seek(m_skip + start - m_begin);

				int count = stop - start;
				bool source_eos = false;
				m_reader->read(count, source_eos, buffer + (start - m_position) * m_channels);

				if(count < stop - start)
					std::fill(buffer + (start - m_position + count) * m_channels,
							  buffer + requested * m_channels, 0.0f);
			}

			float gain = m_muted ? 0.0f : m_volume;
			if(gain != 1.0f)
			{
				for(int i = 0; i < requested * m_channels; i++)
					buffer[i] *= gain;
			}

			m_position += requested;
			length = requested;
		}
	};

	bool isFrameAligned(double time, SampleRate rate)
	{
		if(time < 0)
			return true;

		double frames = time * rate;
		return std::fabs(frames - std::round(frames)) < 1e-4;
	}

	bool sameSettings(const DuckingSettings& a, const DuckingSettings& b)
	{
		return a.threshold == b.threshold && a.ratio == b.ratio &&
			   a.attack == b.attack && a.release == b.release &&
			   a.lookahead == b.lookahead;
	}
}

void duckingCheckSettings(const DuckingSettings& settings)
{
	if(!std::isfinite(settings.threshold) || settings.threshold <= 0.0f)
		throw std::invalid_argument("ducking threshold must be finite and greater than 0");

	if(!std::isfinite(settings.ratio) || settings.ratio < 1.0f)
		throw std::invalid_argument("ducking ratio must be finite and at least 1");

	if(!std::isfinite(settings.attack) || settings.attack < 0.0f)
		throw std::invalid_argument("ducking attack must be finite and non-negative");

	if(!std::isfinite(settings.release) || settings.release < 0.0f)
		throw std::invalid_argument("ducking release must be finite and non-negative");

	if(settings.lookahead < 0 || settings.lookahead > 65536)
		throw std::invalid_argument("ducking lookahead must be between 0 and 65536 output frames");
}

std::shared_ptr<IReader> createDuckingEntryReader(std::shared_ptr<SequenceEntry> entry, Specs specs)
{
	std::lock_guard<ILockable> lock(*entry);

	// Only the supported, deterministic subset is rendered by the ducking path.
	if(!entry->isRelative())
		return nullptr;

	if(entry->getAnimProperty(AP_PITCH)->isAnimated() ||
	   entry->getAnimProperty(AP_PITCH)->readSingle(0.0f) != 1.0f)
		return nullptr;

	if(entry->getAnimProperty(AP_PANNING)->isAnimated() ||
	   entry->getAnimProperty(AP_PANNING)->readSingle(0.0f) != 0.0f)
		return nullptr;

	if(entry->getAnimProperty(AP_VOLUME)->isAnimated())
		return nullptr;

	double begin, end, skip;
	{
		// The supported scope guarantees frame aligned entry positions.
		begin = entry->m_begin;
		end = entry->m_end;
		skip = entry->m_skip;
	}

	if(!isFrameAligned(begin, specs.rate) ||
	   !isFrameAligned(skip, specs.rate) ||
	   (end >= 0 && !isFrameAligned(end, specs.rate)))
		return nullptr;

	std::shared_ptr<ISound> sound = entry->getSound();
	if(!sound)
		return nullptr;

	std::shared_ptr<IReader> source;
	try
	{
		source = sound->createReader();
	}
	catch(Exception&)
	{
		return nullptr;
	}

	if(!source)
		return nullptr;

	Specs source_specs = source->getSpecs();
	if(source_specs.rate != specs.rate ||
	   (source_specs.channels != CHANNELS_MONO && source_specs.channels != CHANNELS_STEREO))
		return nullptr;

	std::shared_ptr<IReader> pitch = std::make_shared<PitchReader>(source, 1.0f);
	std::shared_ptr<IReader> resampler = std::make_shared<LinearResampleReader>(pitch, specs.rate);
	std::shared_ptr<IReader> mapper = std::make_shared<ChannelMapperReader>(resampler, specs.channels);

	int begin_frame = int(std::round(begin * specs.rate));
	int skip_frame = int(std::round(skip * specs.rate));
	int end_frame = end < 0 ? std::numeric_limits<int>::max() :
							  int(std::round(end * specs.rate));
	float volume = entry->getAnimProperty(AP_VOLUME)->readSingle(0.0f);

	return std::shared_ptr<IReader>(new DuckingEntryReader(mapper, begin_frame, skip_frame, end_frame,
														   volume, entry->isMuted(),
														   int(specs.channels)));
}

/******************************************************************************/
/******************************* DuckingKey ***********************************/
/******************************************************************************/

DuckingKey::DuckingKey(std::shared_ptr<SequenceEntry> entry, std::shared_ptr<IReader> reader, int lookahead) :
	m_entry(entry),
	m_reader(reader),
	m_position(0),
	m_history(lookahead + 1, 0.0f),
	m_sound_status(0),
	m_pos_status(0),
	m_muted(false)
{
	snapshotStatus();
}

SequenceEntry* DuckingKey::getEntry() const
{
	return m_entry.get();
}

void DuckingKey::snapshotStatus()
{
	std::lock_guard<ILockable> lock(*m_entry);
	m_sound_status = m_entry->m_sound_status;
	m_pos_status = m_entry->m_pos_status;
	m_muted = m_entry->m_muted;
}

bool DuckingKey::timelineChanged() const
{
	std::lock_guard<ILockable> lock(*m_entry);
	return m_sound_status != m_entry->m_sound_status ||
		   m_pos_status != m_entry->m_pos_status ||
		   m_muted != m_entry->m_muted;
}

void DuckingKey::reset(int channels)
{
	m_reader->seek(0);
	m_position = 0;
	std::fill(m_history.begin(), m_history.end(), 0.0f);
	m_scratch.assign(channels, 0.0f);
}

float DuckingKey::amplitude(int index, int channels)
{
	if(index < 0)
		return 0.0f;

	bool eos = false;
	while(m_position <= index)
	{
		int length = 1;
		m_reader->read(length, eos, m_scratch.data());

		float value = 0.0f;
		if(length > 0)
		{
			for(int c = 0; c < channels; c++)
				value = std::max(value, std::fabs(m_scratch[c]));
		}

		m_history[m_position % m_history.size()] = value;
		m_position++;
	}

	int oldest = m_position - int(m_history.size());
	if(index < oldest)
		return 0.0f;

	return m_history[index % m_history.size()];
}

/******************************************************************************/
/**************************** DuckingEnvelope *********************************/
/******************************************************************************/

DuckingEnvelope::DuckingEnvelope(const DuckingSettings& settings, SampleRate rate) :
	m_settings(settings),
	m_z(0.0f),
	m_position(0),
	m_attack(coefficient(settings.attack, float(rate))),
	m_release(coefficient(settings.release, float(rate)))
{
}

float DuckingEnvelope::coefficient(float time, float rate) const
{
	if(time == 0.0f)
		return 0.0f;

	return std::exp(-1.0f / (rate * time));
}

float DuckingEnvelope::targetGain(float amplitude) const
{
	if(amplitude <= m_settings.threshold)
		return 0.0f;

	return (1.0f - 1.0f / m_settings.ratio) *
		   std::log(m_settings.threshold / amplitude);
}

float DuckingEnvelope::step(DuckingKey& key, int index, int channels)
{
	float amplitude = key.amplitude(index + m_settings.lookahead, channels);
	float target = targetGain(amplitude);
	float coefficient = target < m_z ? m_attack : m_release;

	m_z = coefficient * m_z + (1.0f - coefficient) * target;
	m_position = index + 1;

	return std::exp(m_z);
}

void DuckingEnvelope::rebuild(DuckingKey& key, int position, int channels)
{
	key.reset(channels);

	m_z = 0.0f;
	m_position = 0;

	for(int n = 0; n < position; n++)
		step(key, n, channels);
}

float DuckingEnvelope::gain(DuckingKey& key, int index, int channels)
{
	if(index != m_position)
		rebuild(key, index, channels);

	return step(key, index, channels);
}

/******************************************************************************/
/**************************** DuckingRuntime **********************************/
/******************************************************************************/

DuckingState::DuckingState() :
	target_sound_status(0),
	target_pos_status(0),
	target_muted(false)
{
}

void DuckingState::snapshotTargetStatus()
{
	std::lock_guard<ILockable> lock(*target_entry);
	target_sound_status = target_entry->m_sound_status;
	target_pos_status = target_entry->m_pos_status;
	target_muted = target_entry->m_muted;
}

bool DuckingState::targetTimelineChanged() const
{
	std::lock_guard<ILockable> lock(*target_entry);
	return target_sound_status != target_entry->m_sound_status ||
		   target_pos_status != target_entry->m_pos_status ||
		   target_muted != target_entry->m_muted;
}

DuckingRuntime::DuckingRuntime(Specs specs) :
	m_specs(specs)
{
}

bool DuckingRuntime::hasTargets() const
{
	return !m_states.empty();
}

bool DuckingRuntime::isAssociated(SequenceEntry* entry) const
{
	return m_targets.find(entry) != m_targets.end() ||
		   m_keys.find(entry) != m_keys.end();
}

void DuckingRuntime::sync(const std::list<std::pair<std::shared_ptr<SequenceEntry>, DuckingRule> >& rules,
						  int position)
{
	decltype(m_states) next;
	std::unordered_set<SequenceEntry*> keys;
	std::unordered_set<SequenceEntry*> targets;
	int channels = int(m_specs.channels);

	for(auto& rule : rules)
	{
		SequenceEntry* target_ptr = rule.first.get();
		auto existing = m_states.find(target_ptr);

		bool settings_changed = existing == m_states.end() ||
			!sameSettings(existing->second->settings, rule.second.settings);
		bool key_changed = existing == m_states.end() ||
			existing->second->key_entry.get() != rule.second.key.get();

		if(existing != m_states.end() && !settings_changed && !key_changed)
		{
			auto& state = existing->second;

			if(state->key->timelineChanged())
			{
				// The key moved, was muted or got another sound: the detection
				// history is rebuilt against the new key timeline. The audible
				// key renderer and the detector get independent source cursors.
				auto detect_reader = createDuckingEntryReader(state->key_entry, m_specs);
				auto audible_reader = createDuckingEntryReader(state->key_entry, m_specs);
				if(!detect_reader || !audible_reader)
					continue;

				state->key_reader = audible_reader;
				state->key = std::make_shared<DuckingKey>(state->key_entry, detect_reader,
														   state->settings.lookahead);
				state->envelope->rebuild(*state->key, position, channels);
			}

			// The target timeline may change as well; recreate its renderer as needed.
			if(state->targetTimelineChanged())
			{
				auto reader = createDuckingEntryReader(rule.first, m_specs);
				if(!reader)
					continue;
				state->target_reader = reader;
				state->snapshotTargetStatus();
			}

			next[target_ptr] = state;
			keys.insert(state->key_entry.get());
			targets.insert(target_ptr);
			continue;
		}

		auto detect_reader = createDuckingEntryReader(rule.second.key, m_specs);
		auto audible_reader = createDuckingEntryReader(rule.second.key, m_specs);
		auto target_reader = createDuckingEntryReader(rule.first, m_specs);
		if(!detect_reader || !audible_reader || !target_reader)
			continue;

		auto state = std::make_shared<DuckingState>();
		state->target_entry = rule.first;
		state->key_entry = rule.second.key;
		state->settings = rule.second.settings;
		state->key_reader = audible_reader;
		state->target_reader = target_reader;
		state->key = std::make_shared<DuckingKey>(rule.second.key, detect_reader,
												   rule.second.settings.lookahead);
		state->envelope = std::make_shared<DuckingEnvelope>(rule.second.settings, m_specs.rate);
		state->snapshotTargetStatus();
		state->envelope->rebuild(*state->key, position, channels);

		next[target_ptr] = state;
		keys.insert(rule.second.key.get());
		targets.insert(target_ptr);
	}

	m_states.swap(next);
	m_keys.swap(keys);
	m_targets.swap(targets);
}

void DuckingRuntime::seek(int position)
{
	int channels = int(m_specs.channels);

	for(auto& state : m_states)
		state.second->envelope->rebuild(*state.second->key, position, channels);
}

void DuckingRuntime::setSpecs(Specs specs)
{
	if(m_specs.rate != specs.rate || m_specs.channels != specs.channels)
	{
		m_specs = specs;
		m_states.clear();
		m_keys.clear();
		m_targets.clear();
	}
}

void DuckingRuntime::apply(sample_t* output, int start, int length, float scene_volume)
{
	if(m_states.empty() || length <= 0 || scene_volume == 0.0f)
		return;

	int channels = int(m_specs.channels);
	m_work_buffer.assureSize(length * AUD_SAMPLE_SIZE(m_specs));
	sample_t* work = m_work_buffer.getBuffer();
	bool eos = false;

	// Keys that are not themselves targets contribute their pre-ducking PCM.
	// Each key entry is rendered once even when several rules share it.
	std::unordered_set<SequenceEntry*> rendered;
	for(auto& item : m_states)
	{
		auto& state = item.second;
		SequenceEntry* key_ptr = state->key_entry.get();

		if(!rendered.insert(key_ptr).second)
			continue;

		if(m_targets.find(key_ptr) != m_targets.end())
			// A key that is itself a target is rendered through its own rule.
			continue;

		std::fill(work, work + length * channels, 0.0f);
		state->key_reader->seek(start);
		state->key_reader->read(length, eos, work);

		for(int i = 0; i < length * channels; i++)
			output[i] += work[i] * scene_volume;
	}

	// Targets contribute their envelope attenuated PCM.
	for(auto& item : m_states)
	{
		auto& state = item.second;
		auto& envelope = *state->envelope;
		auto& key = *state->key;

		std::fill(work, work + length * channels, 0.0f);
		state->target_reader->seek(start);
		state->target_reader->read(length, eos, work);

		for(int i = 0; i < length; i++)
		{
			float gain = envelope.gain(key, start + i, channels) * scene_volume;

			for(int c = 0; c < channels; c++)
				output[i * channels + c] += work[i * channels + c] * gain;
		}
	}
}

AUD_NAMESPACE_END
