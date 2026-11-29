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

#pragma once

/**
 * @file DuckingInternal.h
 * @ingroup sequence
 * Internal storage and runtime helpers for entry associated ducking.
 */

#include "Audaspace.h"
#include "IReader.h"
#include "sequence/Ducking.h"
#include "sequence/SequenceEntry.h"
#include "util/Buffer.h"

#include <list>
#include <memory>
#include <unordered_set>
#include <unordered_map>
#include <utility>
#include <vector>

AUD_NAMESPACE_BEGIN

/**
 * Validates the ducking settings, throwing std::invalid_argument on the first
 * invalid field. The existing rules are left untouched on failure.
 */
void duckingCheckSettings(const DuckingSettings& settings);

/**
 * Renders one entry on its own as a scene rate, scene channel count float
 * reader, honoring begin, end, skip, muting and the constant entry volume, but
 * no ducking. The returned reader's sample positions equal scene output
 * frames; samples outside of [begin, end) read as zero, and every read is
 * based on an absolute seek, so block and whole reads are sample identical.
 * Returns nullptr if the entry cannot be rendered by the ducking path.
 */
std::shared_ptr<IReader> createDuckingEntryReader(std::shared_ptr<SequenceEntry> entry, Specs specs);

/**
 * Independent detector state for the key of one ducking rule. Every rule owns
 * its own instance, so targets sharing a key never move each other's source
 * cursors, and every scene reader keeps a separate detection history.
 */
class DuckingKey
{
private:
	std::shared_ptr<SequenceEntry> m_entry;
	std::shared_ptr<IReader> m_reader;

	/// One past the last scene frame rendered by the detector.
	int m_position;

	/// Ring of detector amplitudes, at most lookahead + 1 entries.
	std::vector<float> m_history;

	/// Fixed one frame work buffer.
	std::vector<float> m_scratch;

	/// Timeline status snapshots used to detect key changes between reads.
	int m_sound_status;
	int m_pos_status;
	bool m_muted;

	// delete copy constructor and operator=
	DuckingKey(const DuckingKey&) = delete;
	DuckingKey& operator=(const DuckingKey&) = delete;

public:
	DuckingKey(std::shared_ptr<SequenceEntry> entry, std::shared_ptr<IReader> reader, int lookahead);

	SequenceEntry* getEntry() const;

	/**
	 * Stores the entry timeline status currently represented by this key.
	 */
	void snapshotStatus();

	/**
	 * Whether the key entry moved, changed sound or muting since the last
	 * snapshot.
	 */
	bool timelineChanged() const;

	/**
	 * Restarts detection at scene frame 0, rendering the key timeline from
	 * the beginning.
	 */
	void reset(int channels);

	/**
	 * Returns the detector amplitude for scene frame index, the maximum of
	 * the absolute post-volume key samples over all channels, or zero outside
	 * of the key's valid range. Renders more of the key timeline as needed.
	 */
	float amplitude(int index, int channels);
};

/**
 * Per target log gain envelope state.
 */
class DuckingEnvelope
{
private:
	DuckingSettings m_settings;

	/// The previous envelope value, z[-1] starts at 0.
	float m_z;

	/// The scene frame the next computed envelope belongs to.
	int m_position;

	/// Smoothing coefficients for attack and release.
	float m_attack;
	float m_release;

	// delete copy constructor and operator=
	DuckingEnvelope(const DuckingEnvelope&) = delete;
	DuckingEnvelope& operator=(const DuckingEnvelope&) = delete;

	float coefficient(float time, float rate) const;
	float targetGain(float amplitude) const;

	/**
	 * Advances the envelope by one scene frame and returns the linear gain.
	 */
	float step(DuckingKey& key, int index, int channels);

public:
	DuckingEnvelope(const DuckingSettings& settings, SampleRate rate);

	/**
	 * Recomputes the envelope from scene frame 0 up to position.
	 */
	void rebuild(DuckingKey& key, int position, int channels);

	/**
	 * Returns the linear gain for scene frame index, rebuilding the detection
	 * history first if the envelope is not already at that position.
	 */
	float gain(DuckingKey& key, int index, int channels);
};

/**
 * The runtime state of one rule inside a single SequenceReader.
 * The rule owns independent key and target renderers, so sharing a key
 * between targets never moves another rule's source cursor.
 */
struct DuckingState
{
	std::shared_ptr<SequenceEntry> target_entry;
	std::shared_ptr<SequenceEntry> key_entry;
	DuckingSettings settings;
	std::shared_ptr<DuckingKey> key;
	std::shared_ptr<IReader> key_reader;
	std::shared_ptr<IReader> target_reader;
	std::shared_ptr<DuckingEnvelope> envelope;

	/// Target timeline status snapshots used to detect entry changes.
	int target_sound_status;
	int target_pos_status;
	bool target_muted;

	DuckingState();

	void snapshotTargetStatus();
	bool targetTimelineChanged() const;
};

/**
 * All ducking runtime state of one SequenceReader. Every entry taking part in
 * a rule is rendered here at output sample frame boundaries instead of by the
 * video frame quantized read device. The extra PCM storage is bounded by the
 * lookahead, fixed work buffers and the number of rules.
 */
class DuckingRuntime
{
private:
	Specs m_specs;

	std::unordered_map<SequenceEntry*, std::shared_ptr<DuckingState> > m_states;

	/// Entries that are used as a key by at least one active rule.
	std::unordered_set<SequenceEntry*> m_keys;

	/// Entries that are the target of an active rule.
	std::unordered_set<SequenceEntry*> m_targets;

	Buffer m_work_buffer;

	// delete copy constructor and operator=
	DuckingRuntime(const DuckingRuntime&) = delete;
	DuckingRuntime& operator=(const DuckingRuntime&) = delete;

public:
	explicit DuckingRuntime(Specs specs);

	/**
	 * Whether at least one rule is currently active.
	 */
	bool hasTargets() const;

	/**
	 * Whether the entry takes part in a rule, as key or target, and is
	 * therefore rendered by the sample accurate ducking path.
	 */
	bool isAssociated(SequenceEntry* entry) const;

	/**
	 * Synchronizes the runtime with the rules currently stored on the
	 * sequence. Removed entries take their rules with them, replaced rules
	 * restart the envelope and changed key timelines rebuild the detection
	 * history up to position.
	 */
	void sync(const std::list<std::pair<std::shared_ptr<SequenceEntry>, DuckingRule> >& rules,
			  int position);

	/**
	 * Rebuilds every envelope as if the scene had been rendered from frame 0
	 * up to position, which is what a SequenceReader seek requires.
	 */
	void seek(int position);

	/**
	 * Forgets all state after an output specification change.
	 */
	void setSpecs(Specs specs);

	/**
	 * Renders every associated entry for the scene frames
	 * [start, start + length): keys contribute their pre-ducking PCM, targets
	 * their envelope attenuated PCM, all scaled by scene_volume, and adds the
	 * result to output. Each audible entry is mixed exactly once.
	 */
	void apply(sample_t* output, int start, int length, float scene_volume);
};

AUD_NAMESPACE_END
