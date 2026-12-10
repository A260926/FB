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

#include "FastConverter.hpp"

#include <cstring>
#include <string>

#include "Conversion.hpp"
#include "ConversionChain.hpp"
#include "Dict.hpp"
#include "DictGroup.hpp"
#include "Exception.hpp"
#include "MaxMatchSegmentation.hpp"
#include "UTF8Util.hpp"

using namespace opencc;

namespace {

// Per-thread reusable scratch. Capacity is retained across calls, so after a
// warm-up conversion the working strings and range vectors never reallocate.
struct Scratch {
  std::string cur;
  std::string nxt;
  std::vector<size_t> inRanges;
  std::vector<size_t> outRanges;
};

thread_local Scratch tlsScratch;

} // namespace

FastConverter::FastConverter(const SegmentationPtr& segmentation,
                             const ConversionChainPtr& conversionChain)
    : available(false) {
  const auto mmseg =
      dynamic_cast<const MaxMatchSegmentation*>(segmentation.get());
  if (mmseg == nullptr || conversionChain == nullptr) {
    return;
  }
  BuildIndices(mmseg->GetDict(), &segmentationDicts.dicts);
  if (segmentationDicts.dicts.empty()) {
    return;
  }
  for (const ConversionPtr& conversion : conversionChain->GetConversions()) {
    Stage stage;
    BuildIndices(conversion->GetDict(), &stage.dicts);
    if (stage.dicts.empty()) {
      return;
    }
    stages.push_back(std::move(stage));
  }
  if (stages.empty()) {
    return;
  }
  available = true;
}

std::shared_ptr<const FastDictIndex>
FastConverter::GetIndex(const DictPtr& dict) {
  const Dict* key = dict.get();
  auto it = indexCache.find(key);
  if (it != indexCache.end()) {
    return it->second;
  }
  auto index = std::make_shared<FastDictIndex>(dict);
  indexCache.emplace(key, index);
  return index;
}

void FastConverter::BuildIndices(
    const DictPtr& dict,
    std::vector<std::shared_ptr<const FastDictIndex>>* out) {
  const auto group = std::dynamic_pointer_cast<DictGroup>(dict);
  if (group) {
    for (const DictPtr& sub : group->GetDicts()) {
      BuildIndices(sub, out);
    }
  } else {
    out->push_back(GetIndex(dict));
  }
}

size_t FastConverter::MatchPrefix(const Stage& stage, const char* word,
                                  size_t length,
                                  const FastDictIndex** source) const {
  for (const auto& index : stage.dicts) {
    const size_t hit = index->LongestPrefix(word, length);
    if (hit != FastDictIndex::kNoMatch) {
      if (source != nullptr) {
        *source = index.get();
      }
      return hit;
    }
  }
  return FastDictIndex::kNoMatch;
}

std::string FastConverter::Convert(const std::string& text) const {
  Scratch& sc = tlsScratch;
  sc.cur = text;

  const char* base = sc.cur.c_str();
  // Segmentation mirrors MaxMatchSegmentation: it bounds lookups with the full
  // byte length (textEnd), yet its for-loop only terminates when the cursor
  // lands exactly on a NUL. A NUL swallowed inside a multi-byte advance is
  // therefore skipped, so bytes after it can still be reached and an illegal
  // lead there throws, exactly as before.
  const char* const textEnd = base + sc.cur.size();
  // Conversion::Convert stops a phrase at its first NUL. Detect once whether
  // the input contains any NUL so normal text skips the per-segment scan.
  const bool hasNul =
      std::memchr(base, '\0', sc.cur.size()) != nullptr;

  // --- Maximal-match segmentation -> segment start offsets into sc.cur.
  sc.inRanges.clear();
  const char* p = base;
  const char* runStart = base;
  size_t runLength = 0;
  while (p < textEnd && *p != '\0') {
    const size_t remaining = static_cast<size_t>(textEnd - p);
    const FastDictIndex* source = nullptr;
    const size_t hit = MatchPrefix(segmentationDicts, p, remaining, &source);
    if (hit != FastDictIndex::kNoMatch) {
      if (runLength > 0) {
        sc.inRanges.push_back(static_cast<size_t>(runStart - base));
        runLength = 0;
      }
      size_t keyLength = source->KeySize(hit);
      // Defense in depth, mirroring MaxMatchSegmentation.
      if (keyLength > remaining) {
        keyLength = remaining;
      }
      sc.inRanges.push_back(static_cast<size_t>(p - base));
      p += keyLength;
      runStart = p;
    } else {
      // Throws InvalidUTF8 on an illegal lead byte, identical to the legacy
      // segmenter; a truncated tail is clamped to the remaining bytes.
      size_t charLength = UTF8Util::NextCharLength(p);
      if (charLength > remaining) {
        charLength = remaining;
      }
      if (runLength == 0) {
        runStart = p;
      }
      runLength += charLength;
      p += charLength;
    }
  }
  if (runLength > 0) {
    sc.inRanges.push_back(static_cast<size_t>(runStart - base));
  }
  // Offset one past the final byte the segmentation consumed.
  size_t limit = static_cast<size_t>(p - base);

  // --- Conversion chain. Each stage keeps the same segment count and only
  // rewrites segment contents, so boundaries are carried as start offsets and
  // the two range vectors swap along with the two content buffers.
  std::vector<size_t>* ranges = &sc.inRanges;
  std::vector<size_t>* built = &sc.outRanges;
  for (const Stage& stage : stages) {
    sc.nxt.clear();
    built->clear();
    const char* curBase = sc.cur.c_str();
    const size_t segmentCount = ranges->size();
    for (size_t i = 0; i < segmentCount; ++i) {
      built->push_back(sc.nxt.size());
      const size_t segBegin = (*ranges)[i];
      size_t segEnd =
          (i + 1 < segmentCount) ? (*ranges)[i + 1] : limit;
      // Conversion::Convert scans each segment to its first NUL and stops, so
      // a NUL inside a run truncates that segment's output. Only pay for the
      // scan when the input actually contains a NUL.
      const char* phraseEnd = curBase + segEnd;
      if (hasNul) {
        for (const char* z = curBase + segBegin; z < phraseEnd; ++z) {
          if (*z == '\0') {
            phraseEnd = z;
            break;
          }
        }
      }
      const char* q = curBase + segBegin;
      while (q < phraseEnd) {
        const size_t remaining = static_cast<size_t>(phraseEnd - q);
        const FastDictIndex* source = nullptr;
        const size_t hit = MatchPrefix(stage, q, remaining, &source);
        if (hit != FastDictIndex::kNoMatch) {
          size_t keyLength = source->KeySize(hit);
          if (keyLength > remaining) {
            keyLength = remaining;
          }
          sc.nxt.append(source->ValueData(hit), source->ValueSize(hit));
          q += keyLength;
        } else {
          size_t charLength = UTF8Util::NextCharLength(q);
          if (charLength > remaining) {
            charLength = remaining;
          }
          sc.nxt.append(q, charLength);
          q += charLength;
        }
      }
    }
    sc.cur.swap(sc.nxt);
    std::swap(ranges, built);
    limit = sc.cur.size();
  }

  return sc.cur;
}
