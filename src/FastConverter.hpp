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

#include <memory>
#include <unordered_map>
#include <vector>

#include "Common.hpp"
#include "FastDictIndex.hpp"
#include "Segmentation.hpp"

namespace opencc {

class ConversionChain;

/**
 * Allocation-light conversion engine.
 *
 * The legacy path builds a heap-allocated Segments object, a std::string per
 * segment and per match, and std::ostringstream buffers on every conversion.
 * This engine reproduces the exact same maximal-match segmentation and
 * conversion-chain semantics while reusing per-thread scratch buffers; the hot
 * loop reads dictionary keys and values through stable pointers without
 * materializing a temporary std::string per match.
 *
 * Dictionary lookups go through allocation-free FastDictIndex hash tables
 * built once over the same immutable dictionaries, instead of the marisa
 * louds-trie rank/select walk. A dictionary referenced by more than one stage
 * shares a single index. The ordered index list of every stage preserves
 * DictGroup first-match probe order.
 *
 * It only accelerates the built-in maximal-match segmenter. Configurations
 * using a pluggable segmenter fall back to the legacy path, which is kept
 * unchanged.
 */
class FastConverter {
public:
  FastConverter(const SegmentationPtr& segmentation,
                const ConversionChainPtr& conversionChain);

  bool IsAvailable() const { return available; }

  std::string Convert(const std::string& text) const;

private:
  // One stage of the conversion chain. Each index wraps one concrete
  // dictionary; they are probed in order and the first match wins, exactly
  // like DictGroup::MatchPrefix.
  struct Stage {
    std::vector<std::shared_ptr<const FastDictIndex>> dicts;
  };

  // Returns the shared index for a dictionary, building and caching it once.
  std::shared_ptr<const FastDictIndex> GetIndex(const DictPtr& dict);

  // Appends indices for each concrete dictionary in a (possibly grouped)
  // Dict, preserving DictGroup probe order.
  void BuildIndices(const DictPtr& dict,
                    std::vector<std::shared_ptr<const FastDictIndex>>* out);

  // Longest-prefix match across a stage's dictionary group. Returns the
  // matched entry index within the responsible FastDictIndex, or kNoMatch.
  // Mirrors DictGroup::MatchPrefix semantics (first dictionary with a hit).
  size_t MatchPrefix(const Stage& stage, const char* word, size_t length,
                     const FastDictIndex** source) const;

  bool available;
  Stage segmentationDicts;
  std::vector<Stage> stages;
  // One index per underlying dictionary, shared across every stage that uses
  // it (keyed by the immutable dictionary's identity).
  std::unordered_map<const Dict*, std::shared_ptr<FastDictIndex>> indexCache;
};

} // namespace opencc
