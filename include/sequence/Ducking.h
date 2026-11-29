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
 * @file Ducking.h
 * @ingroup sequence
 * The DuckingSettings structure for entry associated sidechain ducking.
 */

#include "Audaspace.h"

AUD_NAMESPACE_BEGIN

/**
 * This structure stores the settings of a lookahead ducking rule that
 * lowers one sequenced entry (the target) depending on the rendered signal
 * of another sequenced entry (the key).
 *
 * The detector measures the key signal lookahead output frames ahead of the
 * target position. Detection runs on the key's pre-ducking PCM, including the
 * key's own volume but never any ducking gain, so a key that is itself a
 * target cannot create recursion.
 *
 * Only the target is attenuated; the rule itself does not add an audible
 * source and the key is never altered.
 */
struct DuckingSettings
{
	/**
	 * Detection threshold as a linear absolute sample amplitude.
	 * Must be finite and greater than 0.
	 */
	float threshold;

	/**
	 * Compression ratio applied above the threshold, 1 means no gain change.
	 * Must be finite and at least 1.
	 */
	float ratio;

	/**
	 * Attack time in seconds used while the target gain decreases.
	 * Must be finite and non-negative. A value of 0 applies the target
	 * gain instantly.
	 */
	float attack;

	/**
	 * Release time in seconds used while the target gain increases.
	 * Must be finite and non-negative. A value of 0 applies the target
	 * gain instantly.
	 */
	float release;

	/**
	 * Lookahead in output sample frames, in the range [0, 65536].
	 * The lookahead only delays the gain envelope internally; it neither
	 * delays the rendered scene nor plays the key early.
	 */
	int lookahead;
};

AUD_NAMESPACE_END
