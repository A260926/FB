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

#include "FastDictIndex.hpp"

#include <cstring>
#include <unordered_map>

#include "Dict.hpp"
#include "DictEntry.hpp"
#include "Lexicon.hpp"
#include "UTF8Util.hpp"

using namespace opencc;

namespace {

constexpr uint32_t kFnvOffsetBasis = 2166136261u;

// Smallest power of two strictly larger than twice the entry count, so the
// table load factor stays at or below 0.5 (short probe chains).
size_t TableCapacity(size_t entryCount) {
  size_t capacity = 8;
  const size_t target = entryCount * 2 + 1;
  while (capacity < target) {
    capacity <<= 1;
  }
  return capacity;
}

} // namespace

void FastDictIndex::Build(const DictPtr& dict) {
  const LexiconPtr& lexicon = dict->GetLexicon();
  entries.clear();
  table.clear();
  firstCharKeys.clear();
  firstCharMax.clear();
  firstCharTable.clear();
  maxKeyLength = 0;
  mask = 0;
  firstCharMask = 0;
  if (lexicon == nullptr || lexicon->Length() == 0) {
    return;
  }
  entries.reserve(lexicon->Length());
  // First UTF-8 character byte sequence -> longest key starting with it.
  std::unordered_map<std::string, size_t> firstCharMaxMap;
  for (size_t i = 0; i < lexicon->Length(); ++i) {
    const DictEntry* src = lexicon->At(i);
    if (src == nullptr) {
      continue;
    }
    Entry entry;
    entry.key = src->Key();
    entry.value = src->GetDefault();
    const size_t keyLength = entry.key.size();
    if (keyLength > maxKeyLength) {
      maxKeyLength = keyLength;
    }
    const size_t firstLength =
        UTF8Util::NextCharLengthNoException(entry.key.c_str());
    if (firstLength > 0 && firstLength <= keyLength) {
      std::string first(entry.key.data(), firstLength);
      auto it = firstCharMaxMap.find(first);
      if (it == firstCharMaxMap.end()) {
        firstCharMaxMap.emplace(std::move(first), keyLength);
      } else if (keyLength > it->second) {
        it->second = keyLength;
      }
    }
    entries.push_back(std::move(entry));
  }
  // Main key table.
  const size_t capacity = TableCapacity(entries.size());
  table.assign(capacity, 0);
  mask = capacity - 1;
  for (uint32_t idx = 1; idx <= entries.size(); ++idx) {
    const std::string& key = entries[idx - 1].key;
    uint32_t hash = kFnvOffsetBasis;
    for (char c : key) {
      hash = HashByte(hash, static_cast<unsigned char>(c));
    }
    size_t slot = hash & mask;
    while (table[slot] != 0) {
      // Dictionary keys are unique; an occupied different-key slot is a probe.
      slot = (slot + 1) & mask;
    }
    table[slot] = idx;
  }
  // First-character gate table.
  firstCharKeys.reserve(firstCharMaxMap.size());
  firstCharMax.reserve(firstCharMaxMap.size());
  for (const auto& kv : firstCharMaxMap) {
    firstCharKeys.push_back(kv.first);
    firstCharMax.push_back(kv.second);
  }
  const size_t firstCapacity = TableCapacity(firstCharKeys.size());
  firstCharTable.assign(firstCapacity, 0);
  firstCharMask = firstCapacity - 1;
  for (uint32_t idx = 1; idx <= firstCharKeys.size(); ++idx) {
    const std::string& first = firstCharKeys[idx - 1];
    uint32_t hash = kFnvOffsetBasis;
    for (char c : first) {
      hash = HashByte(hash, static_cast<unsigned char>(c));
    }
    size_t slot = hash & firstCharMask;
    while (firstCharTable[slot] != 0) {
      slot = (slot + 1) & firstCharMask;
    }
    firstCharTable[slot] = idx;
  }
}

size_t FastDictIndex::FindSlot(uint32_t hash, const char* word,
                                size_t length) const {
  size_t slot = hash & mask;
  while (table[slot] != 0) {
    const Entry& resident = entries[table[slot] - 1];
    if (resident.key.size() == length &&
        std::memcmp(resident.key.data(), word, length) == 0) {
      return slot;
    }
    slot = (slot + 1) & mask;
  }
  return slot;
}

size_t FastDictIndex::FirstCharMaxLength(uint32_t hash, const char* word,
                                         size_t charLength) const {
  size_t slot = hash & firstCharMask;
  while (firstCharTable[slot] != 0) {
    const uint32_t idx = firstCharTable[slot];
    const std::string& candidate = firstCharKeys[idx - 1];
    if (candidate.size() == charLength &&
        std::memcmp(candidate.data(), word, charLength) == 0) {
      return firstCharMax[idx - 1];
    }
    slot = (slot + 1) & firstCharMask;
  }
  return 0;
}

size_t FastDictIndex::LongestPrefix(const char* word, size_t length) const {
  if (table.empty() || length == 0) {
    return kNoMatch;
  }
  const size_t globalCap = (maxKeyLength < length) ? maxKeyLength : length;
  // First-character gate: a single probe rejects positions where no key can
  // start (the common case in running text) and yields the longest key reach
  // from this first character, bounding the rest of the scan.
  const size_t firstLength = UTF8Util::NextCharLengthNoException(word);
  if (firstLength == 0 || firstLength > globalCap) {
    return kNoMatch;
  }
  uint32_t hash = kFnvOffsetBasis;
  for (size_t b = 0; b < firstLength; ++b) {
    hash = HashByte(hash, static_cast<unsigned char>(word[b]));
  }
  const size_t charMaxLength = FirstCharMaxLength(hash, word, firstLength);
  if (charMaxLength == 0) {
    return kNoMatch;
  }
  const size_t cap = (charMaxLength < globalCap) ? charMaxLength : globalCap;
  size_t best = kNoMatch;
  size_t i = firstLength;
  // A one-character key may itself match.
  size_t slot = FindSlot(hash, word, i);
  if (table[slot] != 0) {
    best = table[slot] - 1;
  }
  // Continue over later UTF-8 boundaries only while within this character's
  // reach; never past the input or a dictionary key of this starting char.
  while (i < cap) {
    const size_t charLength = UTF8Util::NextCharLengthNoException(word + i);
    if (charLength == 0 || i + charLength > cap) {
      break;
    }
    for (size_t b = 0; b < charLength; ++b) {
      hash = HashByte(hash, static_cast<unsigned char>(word[i + b]));
    }
    i += charLength;
    slot = FindSlot(hash, word, i);
    if (table[slot] != 0) {
      best = table[slot] - 1;
    }
  }
  return best;
}
