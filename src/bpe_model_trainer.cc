// Copyright 2016 Google Inc.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "bpe_model_trainer.h"

#include <algorithm>
#include <cstdint>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#include "pretokenizer_for_training.h"
#include "third_party/absl/container/flat_hash_map.h"
#include "third_party/absl/container/flat_hash_set.h"
#include "third_party/absl/strings/str_join.h"
#include "third_party/absl/strings/str_replace.h"
#include "util.h"

namespace sentencepiece {
namespace bpe {

// ---------------------------------------------------------------------------
// Fast single-threaded BPE trainer.
//
// The original trainer rescanned a bounded "active" set of symbols (kept in
// ordered trees) every iteration and recomputed each candidate's frequency by
// walking per-symbol position sets, which made training O(vocab * active *
// positions) and dominated runtime on unsegmented CJK text.
//
// This implementation keeps the exact same merge semantics and selection
// rules but maintains the data needed for each merge incrementally:
//  - every sentence is a doubly linked list of symbol slots;
//  - every bigram occurrence is a node in an intrusive doubly linked list,
//    so adjacency updates after a merge are O(1);
//  - bigram frequencies are updated with deltas while a merge is processed,
//    instead of being recomputed by scanning whole position sets;
//  - a lazy max-priority queue holds candidate bigrams; stale entries are
//    discarded when popped.
//
// The periodic "active symbol" refresh (every 100 emitted pieces, top 5%, at
// least 1000 candidates) and the frequency/length/lexicographic tie-breaking
// are preserved, so the produced vocabulary is identical line by line.
// ---------------------------------------------------------------------------
namespace {

// Symbol handles are int32: characters are positive (codepoint + 1),
// bigram symbols are negative (-(pair id + 1)). 0 marks a removed slot.
constexpr int32_t kDeadSlot = 0;

inline int32_t CharHandle(char32 c) { return static_cast<int32_t>(c) + 1; }
inline int32_t PairHandle(int32_t pid) { return -(pid + 1); }
inline bool IsCharHandle(int32_t h) { return h > 0; }
inline char32_t HandleChar(int32_t h) { return static_cast<char32_t>(h - 1); }

struct Pair {
  int32_t left = kDeadSlot;
  int32_t right = kDeadSlot;
  uint64_t fp = 0;
  int64_t freq = 0;
  int32_t char_len = 0;  // number of Unicode code points in |text|
  std::string text;      // UTF-8 piece text, used for tie-breaking and output
  int32_t head_occ = -1;
  uint32_t gen = 0;  // bumped whenever |freq| changes.
  bool active = false;
  bool dead = false;
};

struct Doc {
  std::vector<int32_t> sym;    // symbol handle per slot, kDeadSlot once merged
  std::vector<int32_t> prev;   // previous live slot
  std::vector<int32_t> next;   // next live slot
  std::vector<int32_t> occ;    // id of the occurrence starting at this slot
  int64_t weight = 1;
};

// Pool of bigram occurrences with a free list; all arrays grow together.
struct OccurrencePool {
  std::vector<int32_t> prev;
  std::vector<int32_t> next;
  std::vector<int32_t> sent;
  std::vector<int32_t> slot;
  std::vector<int32_t> pair;
  int32_t free_head = -1;

  int32_t Alloc() {
    if (free_head != -1) {
      const int32_t id = free_head;
      free_head = next[id];
      return id;
    }
    const int32_t id = static_cast<int32_t>(prev.size());
    prev.push_back(-1);
    next.push_back(-1);
    sent.push_back(-1);
    slot.push_back(-1);
    pair.push_back(-1);
    return id;
  }

  void Release(int32_t id) {
    next[id] = free_head;
    free_head = id;
  }
};

struct QueueEntry {
  int64_t freq;
  uint32_t gen;
  int32_t pid;
};

}  // namespace

struct Trainer::Impl {
  Impl(Trainer *owner) : owner(owner) {}

  Trainer *owner;

  // All bigram symbols, stable indices (dead entries are never recycled so
  // stale queue entries can always resolve their pair).
  std::vector<Pair> pairs;

  // Single fingerprint-to-symbol map, mirroring the original trainer's
  // symbols_cache_ with the identical insertion/removal sequence: bigram
  // entries map to their pair id, character entries map to -1. Its iteration
  // order determines the tie-breaking of the periodic active-set pruning, so
  // it must not be replaced by creation-ordered bookkeeping.
  absl::flat_hash_map<uint64_t, int32_t> symbols_cache;

  // Character symbols.
  absl::flat_hash_map<char32, int32_t> char_handle;

  std::vector<Doc> docs;
  OccurrencePool occs;

  // Per-merge-step frequency delta scratch space, stamped to avoid clearing.
  std::vector<int64_t> delta_val;
  std::vector<uint32_t> delta_stamp;
  uint32_t step_seq = 0;
  std::vector<int32_t> touched;
  std::vector<int32_t> occ_snapshot;
  size_t active_count = 0;

  struct QueueCmp {
    const std::vector<Pair> *pairs;
    // Returns true when |a| is a worse candidate than |b| (max-heap).
    // Frequency comes from the per-entry snapshot so the ordering of entries
    // already in the heap never changes when a pair's live frequency is
    // updated (the heap invariant would otherwise be invalidated). Piece text
    // and length are immutable for a given pair, so reading them live is safe.
    bool operator()(const QueueEntry &a, const QueueEntry &b) const {
      const Pair &x = (*pairs)[a.pid];
      const Pair &y = (*pairs)[b.pid];
      if (a.freq != b.freq) return a.freq < b.freq;
      if (x.char_len != y.char_len)
        return x.char_len > y.char_len;
      if (x.text != y.text) return x.text > y.text;
      // Duplicated pieces (same string reached via different merge paths) are
      // indistinguishable to the original scan; it keeps the first one it
      // meets while walking the pointer-ordered active tree, i.e. the pair
      // created earliest. Pair ids mirror that creation order.
      return a.pid > b.pid;
    }
  };
  std::priority_queue<QueueEntry, std::vector<QueueEntry>, QueueCmp> queue{
      QueueCmp{nullptr}};

  uint64_t SymbolFp(int32_t h) const {
    return IsCharHandle(h) ? static_cast<uint64_t>(HandleChar(h))
                           : pairs[PairHandlePid(h)].fp;
  }

  static int32_t PairHandlePid(int32_t h) { return -(h + 1); }

  // Number of Unicode code points represented by a symbol handle.
  int32_t SymbolLen(int32_t h) const {
    return IsCharHandle(h) ? 1 : pairs[PairHandlePid(h)].char_len;
  }

  // UTF-8 text of a symbol handle.
  std::string SymbolText(int32_t h) const {
    return IsCharHandle(h)
               ? string_util::UnicodeCharToUTF8(HandleChar(h))
               : pairs[PairHandlePid(h)].text;
  }

  int32_t GetChar(char32 c) {
    const auto it = char_handle.find(c);
    if (it != char_handle.end()) return it->second;
    const int64_t freq =
        port::FindWithDefault(owner->required_chars_, c, 1);
    CHECK_GT(freq, 0);
    const int32_t h = CharHandle(c);
    char_handle.emplace(c, h);
    // Baseline inserts character symbols into symbols_cache_ keyed by fp == c.
    symbols_cache.emplace(static_cast<uint64_t>(c), -1);
    return h;
  }

  // Returns the pair id for (left, right), creating it when first seen.
  // Returns -1 when the resulting piece is not a valid sentence piece.
  int32_t GetOrCreatePair(int32_t left, int32_t right) {
    if (left == kDeadSlot || right == kDeadSlot) return -1;
    // Pairs involving the UNK character are not allowed.
    if (IsCharHandle(left) && HandleChar(left) == TrainerInterface::kUNKChar)
      return -1;
    if (IsCharHandle(right) && HandleChar(right) == TrainerInterface::kUNKChar)
      return -1;

    const uint64_t fp = port::FingerprintCat(SymbolFp(left), SymbolFp(right));
    const auto it = symbols_cache.find(fp);
    if (it != symbols_cache.end()) return it->second;

    // Build the piece text from the two child pieces.
    const std::string left_text = SymbolText(left);
    const std::string right_text = SymbolText(right);
    std::string text;
    text.reserve(left_text.size() + right_text.size());
    text = left_text;
    text += right_text;

    // Decode the assembled text to run the same piece-validity check on the
    // exact codepoint sequence the original trainer builds.
    const string_util::UnicodeText ut =
        string_util::UTF8ToUnicodeText(text);
    if (!owner->IsValidSentencePiece(ut)) return -1;

    const int32_t pid = static_cast<int32_t>(pairs.size());
    Pair p;
    p.left = left;
    p.right = right;
    p.fp = fp;
    p.char_len = SymbolLen(left) + SymbolLen(right);
    p.text = std::move(text);
    // A newly discovered bigram joins the active set immediately, matching
    // AddNewPair(); the periodic refresh may prune it again later.
    p.active = true;
    pairs.push_back(std::move(p));
    symbols_cache.emplace(fp, pid);
    delta_val.push_back(0);
    delta_stamp.push_back(0);
    ++active_count;
    return pid;
  }

  void LinkOccurrence(int32_t pid, int32_t sid, int32_t slot) {
    // Getting a new occurrence re-activates the pair, mirroring
    // AddNewPair()'s active_symbols_.insert() even for cached symbols.
    if (!pairs[pid].active) {
      pairs[pid].active = true;
      ++active_count;
    }
    const int32_t oid = occs.Alloc();
    occs.sent[oid] = sid;
    occs.slot[oid] = slot;
    occs.pair[oid] = pid;
    occs.prev[oid] = -1;
    occs.next[oid] = pairs[pid].head_occ;
    if (pairs[pid].head_occ != -1)
      occs.prev[pairs[pid].head_occ] = oid;
    pairs[pid].head_occ = oid;
    docs[sid].occ[slot] = oid;
  }

  void UnlinkOccurrence(int32_t oid) {
    const int32_t pid = occs.pair[oid];
    const int32_t pr = occs.prev[oid];
    const int32_t nx = occs.next[oid];
    if (pr == -1)
      pairs[pid].head_occ = nx;
    else
      occs.next[pr] = nx;
    if (nx != -1) occs.prev[nx] = pr;
    docs[occs.sent[oid]].occ[occs.slot[oid]] = -1;
    occs.Release(oid);
  }

  void AddDelta(int32_t pid, int64_t v) {
    if (delta_stamp[pid] != step_seq) {
      delta_stamp[pid] = step_seq;
      delta_val[pid] = 0;
      touched.push_back(pid);
    }
    delta_val[pid] += v;
  }

  // Rebuilds the active candidate set, mirroring UpdateActiveSymbols():
  // top 5% (at least 1000) most frequent bigrams, compared by frequency only.
  void RefreshActive() {
    // Candidate order follows symbols_cache iteration, exactly as the
    // original trainer walks symbols_cache_. partial_sort is not stable, so
    // equal-frequency boundary elements are chosen by this iteration order;
    // reproducing it keeps the pruned set identical.
    // Compact (frequency, pid) records keep the partial_sort working set
    // cache-resident: the comparator otherwise chases pointers into the large
    // Pair struct on every comparison. Records are emitted in symbols_cache
    // iteration order and are still compared by frequency only, so the
    // non-stable pruning boundary is reproduced exactly.
    struct Cand {
      int64_t freq;
      int32_t pid;
    };
    std::vector<Cand> alive;
    alive.reserve(symbols_cache.size());
    // Every live bigram is present in symbols_cache, so active flags can be
    // reset in this same pass instead of a separate sweep over all pairs.
    for (const auto &it : symbols_cache) {
      const int32_t pid = it.second;
      if (pid < 0) continue;  // character entry
      pairs[pid].active = false;
      if (!pairs[pid].dead) alive.push_back(Cand{pairs[pid].freq, pid});
    }
    active_count = 0;

    constexpr int kMinActiveSymbolsSize = 1000;
    constexpr float kTopFrequentRatio = 0.05f;
    const int cache_size = static_cast<int>(symbols_cache.size());
    const int size = std::min<int>(
        std::max<int>(kMinActiveSymbolsSize,
                      static_cast<int>(cache_size * kTopFrequentRatio)),
        static_cast<int>(alive.size()));

    if (!alive.empty()) {
      std::partial_sort(
          alive.begin(), alive.begin() + size, alive.end(),
          [](const Cand &a, const Cand &b) { return a.freq > b.freq; });
      for (int i = 0; i < size; ++i) pairs[alive[i].pid].active = true;
      active_count = static_cast<size_t>(size);

      LOG(INFO) << "Updating active symbols. max_freq=" << alive.front().freq
                << " min_freq=" << alive[size - 1].freq;
    }

    // Rebuild the lazy queue from the current active set.
    queue = std::priority_queue<QueueEntry, std::vector<QueueEntry>, QueueCmp>(
        QueueCmp{&pairs});
    for (int i = 0; i < size; ++i) {
      const int32_t pid = alive[i].pid;
      queue.push(QueueEntry{pairs[pid].freq, pairs[pid].gen, pid});
    }
  }

  // Pops the best active candidate, discarding stale queue entries.
  int32_t PopBest() {
    while (!queue.empty()) {
      const QueueEntry e = queue.top();
      queue.pop();
      const Pair &p = pairs[e.pid];
      if (p.dead || !p.active) continue;
      if (p.gen != e.gen || p.freq != e.freq) continue;
      return e.pid;
    }
    return -1;
  }

  // Replaces every current occurrence of pair |best| with its merged symbol.
  void Merge(int32_t best) {
    ++step_seq;
    touched.clear();
    occ_snapshot.clear();
    for (int32_t oid = pairs[best].head_occ; oid != -1;
         oid = occs.next[oid]) {
      occ_snapshot.push_back(oid);
    }
    // The original trainer walks each pair's positions in ascending
    // (sentence, slot) order via a sorted set. Processing in the same order
    // keeps the sequence of newly created symbols identical, which in turn
    // keeps the cache insertion history and tie-breaking identical.
    std::sort(occ_snapshot.begin(), occ_snapshot.end(),
              [this](int32_t a, int32_t b) {
                if (occs.sent[a] != occs.sent[b])
                  return occs.sent[a] < occs.sent[b];
                return occs.slot[a] < occs.slot[b];
              });

    const int32_t merged = PairHandle(best);
    const int32_t want_left = pairs[best].left;
    const int32_t want_right = pairs[best].right;
    for (const int32_t oid : occ_snapshot) {
      const int32_t sid = occs.sent[oid];
      const int32_t left = occs.slot[oid];
      Doc &s = docs[sid];

      // Skip occurrences made stale by an overlapping merge earlier in this
      // same step. The original trainer relies on sorted positions and nulled
      // slots; validating both endpoint symbols is order-independent and
      // equivalent because merged symbol handles are unique.
      if (s.sym[left] != want_left) continue;
      const int32_t right = s.next[left];
      if (right == -1 || s.sym[right] != want_right) continue;

      const int32_t prev = s.prev[left];
      const int32_t next = s.next[right];
      const int64_t weight = s.weight;

      // Invalidate the two neighbouring bigrams, unless they are the pair
      // currently being merged.
      if (prev != -1 && s.occ[prev] != -1) {
        const int32_t neighbour = occs.pair[s.occ[prev]];
        if (neighbour != best) {
          UnlinkOccurrence(s.occ[prev]);
          AddDelta(neighbour, -weight);
        }
      }
      if (next != -1 && s.occ[right] != -1) {
        const int32_t neighbour = occs.pair[s.occ[right]];
        if (neighbour != best) {
          UnlinkOccurrence(s.occ[right]);
          AddDelta(neighbour, -weight);
        }
      }

      // Merge the two slots: |left| keeps the merged symbol, |right| dies.
      s.sym[left] = merged;
      s.sym[right] = kDeadSlot;
      s.next[left] = next;
      if (next != -1) s.prev[next] = left;

      // Form the new neighbouring bigrams.
      if (prev != -1) {
        const int32_t pid = GetOrCreatePair(s.sym[prev], merged);
        if (pid != -1) {
          LinkOccurrence(pid, sid, prev);
          AddDelta(pid, weight);
        }
      }
      if (next != -1) {
        const int32_t pid = GetOrCreatePair(merged, s.sym[next]);
        if (pid != -1) {
          LinkOccurrence(pid, sid, left);
          AddDelta(pid, weight);
        } else {
          s.occ[left] = -1;
        }
      } else {
        // No new bigram starts at |left|, so its old occurrence mapping must
        // not dangle (the node is released with the merged pair below).
        s.occ[left] = -1;
      }
    }

    // Apply batched frequency updates, one queue entry per affected pair.
    // Frequencies are kept exact for every pair (even inactive ones that may
    // be re-activated later); only active pairs get a fresh queue entry. A
    // pair re-activated during this step is pushed even when its net delta is
    // zero, since the last refresh left it with no queue entry at all.
    for (const int32_t pid : touched) {
      if (pairs[pid].dead) continue;
      if (delta_val[pid] != 0) {
        pairs[pid].freq += delta_val[pid];
        ++pairs[pid].gen;
      }
      if (pairs[pid].active)
        queue.push(QueueEntry{pairs[pid].freq, pairs[pid].gen, pid});
    }

    // All occurrences of the merged pair are gone; recycle their nodes.
    int32_t oid = pairs[best].head_occ;
    while (oid != -1) {
      const int32_t nx = occs.next[oid];
      occs.Release(oid);
      oid = nx;
    }
    pairs[best].head_occ = -1;
    pairs[best].dead = true;
    if (pairs[best].active) {
      pairs[best].active = false;
      --active_count;
    }
    symbols_cache.erase(pairs[best].fp);
  }
};

util::Status Trainer::Train() {
  RETURN_IF_ERROR(status());

  CHECK_OR_RETURN(normalizer_spec_.escape_whitespaces());
  CHECK_EQ_OR_RETURN(TrainerSpec::BPE, trainer_spec_.model_type());

  // Load all sentences.
  RETURN_IF_ERROR(LoadSentences());

  if (trainer_spec_.split_by_whitespace()) {
    SplitSentencesByWhitespace();
  }

  // Pretokenizer applied only in training time.
  // Pretokenizer is used as a constraint of piece extractions.
  const auto *pretokenizer = SentencePieceTrainer::GetPretokenizerForTraining();

  if (pretokenizer || !trainer_spec_.pretokenization_delimiter().empty()) {
    absl::string_view delimiter = trainer_spec_.pretokenization_delimiter();
    LOG(INFO) << "Preprocessing with pretokenizer...";
    for (auto &w : sentences_) {
      if (pretokenizer) {
        w.first = absl::StrJoin(pretokenizer->PreTokenize(w.first),
                                TrainerInterface::kUPPBoundaryStr);
      } else if (!delimiter.empty()) {
        w.first = absl::StrReplaceAll(
            w.first, {{delimiter, TrainerInterface::kUPPBoundaryStr}});
      }
    }
  }

  Impl impl(this);

  // Build the linked-list documents and all initial bigrams.
  impl.docs.resize(sentences_.size());
  size_t total_slots = 0;  // total initial adjacencies, an exact upper bound
                           // on simultaneously live bigram occurrences.
  for (size_t sid = 0; sid < sentences_.size(); ++sid) {
    const auto &text = sentences_[sid].first;
    Doc &s = impl.docs[sid];
    s.weight = sentences_[sid].second;
    const string_util::UnicodeText ut =
        string_util::UTF8ToUnicodeText(text);
    const size_t n = ut.size();
    s.sym.resize(n);
    s.prev.resize(n);
    s.next.resize(n);
    s.occ.assign(n, -1);
    for (size_t i = 0; i < n; ++i) {
      s.sym[i] = impl.GetChar(ut[i]);
      s.prev[i] = static_cast<int32_t>(i) - 1;
      s.next[i] = static_cast<int32_t>(i) + 1;
    }
    if (n > 0) {
      s.next[n - 1] = -1;
      total_slots += n - 1;
    }
  }

  // Merges only ever remove adjacencies, so the occurrence pool never holds
  // more than total_slots live nodes; reserve once to avoid re-growth.
  impl.occs.prev.reserve(total_slots);
  impl.occs.next.reserve(total_slots);
  impl.occs.sent.reserve(total_slots);
  impl.occs.slot.reserve(total_slots);
  impl.occs.pair.reserve(total_slots);

  for (size_t sid = 0; sid < impl.docs.size(); ++sid) {
    Doc &s = impl.docs[sid];
    for (size_t slot = 0; slot + 1 < s.sym.size(); ++slot) {
      const int32_t pid = impl.GetOrCreatePair(s.sym[slot], s.sym[slot + 1]);
      if (pid != -1) {
        impl.LinkOccurrence(pid, static_cast<int32_t>(sid),
                            static_cast<int32_t>(slot));
        impl.pairs[pid].freq += s.weight;
      }
    }
  }

  const int vocab_size =
      trainer_spec_.vocab_size() - meta_pieces_.size() - required_chars_.size();
  CHECK_GE_OR_RETURN(vocab_size, 0);

  // We may see duplicated pieces that are extracted with different path.
  absl::flat_hash_set<std::string> dup;

  CHECK_OR_RETURN(final_pieces_.empty());
  while (final_pieces_.size() < static_cast<size_t>(vocab_size)) {
    constexpr int kUpdateActiveSymbolsInteval = 100;
    if (final_pieces_.size() % kUpdateActiveSymbolsInteval == 0) {
      impl.RefreshActive();
    }

    const int32_t best_pid = impl.PopBest();
    if (best_pid == -1) {
      LOG(WARNING) << "No valid symbol found";
      break;
    }
    const Pair &best_pair = impl.pairs[best_pid];

    if (!dup.insert(best_pair.text).second) {
      // Removes the pair so it is not selected again.
      impl.pairs[best_pid].dead = true;
      impl.pairs[best_pid].active = false;
      --impl.active_count;
      impl.symbols_cache.erase(best_pair.fp);
      continue;
    }

    // Stores the best_symbol in the final output.
    final_pieces_.emplace_back(best_pair.text,
                               -static_cast<float>(final_pieces_.size()));

    if (final_pieces_.size() % 20 == 0) {
      LOG(INFO) << "Added: freq=" << best_pair.freq
                << " size=" << final_pieces_.size()
                << " all=" << impl.symbols_cache.size()
                << " active=" << impl.active_count
                << " piece=" << best_pair.text;
    }

    impl.Merge(best_pid);
  }

  // Adds required_chars_
  for (const auto &w : Sorted(required_chars_)) {
    const int32_t h = impl.GetChar(w.first);
    const std::string piece =
        string_util::UnicodeTextToUTF8({HandleChar(h)});
    final_pieces_.emplace_back(piece,
                               -static_cast<float>(final_pieces_.size()));
  }

  return Save();
}
}  // namespace bpe
}  // namespace sentencepiece
