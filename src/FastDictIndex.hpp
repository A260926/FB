/*
 * Open Chinese Convert
 *
 * Copyright 2010-2026 Carbo Kuo and contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "Common.hpp"

namespace opencc {

class Dict;

/**
 * Read-only, allocation-free hash index over an existing dictionary.
 *
 * The bundled dictionaries are queried through a marisa louds trie, whose
 * every lookup runs a sequence of rank/select bit operations. This index
 * pre-builds a flat open-addressing table over the same immutable entries so
 * the hot conversion loop resolves a key with a handful of arithmetic ops and
 * at most a couple of compact table probes, without any heap allocation.
 *
 * It owns private copies of each entry's key and default value (resolved once
 * at construction through the public DictEntry API), so it does not require
 * any change to the public dictionary entry interface. Lookup semantics match
 * Dict::MatchPrefix, including maximal (longest) prefix matching on UTF-8
 * character boundaries.
 */
class FastDictIndex {
public:
  static constexpr size_t kNoMatch = static_cast<size_t>(-1);

  FastDictIndex() : mask(0), maxKeyLength(0), firstCharMask(0) {}

  explicit FastDictIndex(const DictPtr& dict) { Build(dict); }

  void Build(const DictPtr& dict);

  bool empty() const { return entries.empty(); }

  size_t KeyMaxLength() const { return maxKeyLength; }

  // Index of the entry whose key is the longest UTF-8-boundary prefix of the
  // [word, word+length) byte range, or kNoMatch when nothing matches.
  size_t LongestPrefix(const char* word, size_t length) const;

  const char* KeyData(size_t index) const { return entries[index].key.data(); }

  size_t KeySize(size_t index) const { return entries[index].key.size(); }

  const char* ValueData(size_t index) const {
    return entries[index].value.data();
  }

  size_t ValueSize(size_t index) const {
    return entries[index].value.size();
  }

private:
  struct Entry {
    std::string key;
    std::string value;
  };

  // FNV-1a 32-bit, incremental so a longest-prefix scan hashes each byte once.
  static inline uint32_t HashByte(uint32_t hash, unsigned char byte) {
    return (hash ^ byte) * 16777619u;
  }

  // Returns the slot of an existing key, or the empty slot where it would be
  // inserted. Callers distinguish the two by testing whether the slot is 0.
  size_t FindSlot(uint32_t hash, const char* word, size_t length) const;

  // Longest key length for the word's first character, or 0 when no key starts
  // with that character.
  size_t FirstCharMaxLength(uint32_t hash, const char* word,
                            size_t charLength) const;

  // Owned entry copies; table values are 1-based indices here (0 = empty).
  std::vector<Entry> entries;
  std::vector<uint32_t> table;
  size_t mask;
  size_t maxKeyLength;
  // Distinct first-character byte sequences with the longest key length that
  // starts with each, and their own lookup table.
  std::vector<std::string> firstCharKeys;
  std::vector<size_t> firstCharMax;
  std::vector<uint32_t> firstCharTable;
  size_t firstCharMask;
};

} // namespace opencc
