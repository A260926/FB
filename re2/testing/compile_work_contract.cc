// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

// Contract test for the per-RE2, default-off compile-work budget:
//
//   RE2::Options::set_compile_work_limit(uint64_t)   (0 = unlimited)
//   RE2::compile_work() -> source_bytes/regexp_nodes/walk_visits/
//                           inst_slots/total + phase (all uint64_t)
//   RE2::ErrorCompileWorkLimit with Parse/Simplify/Forward/Reverse phases
//
// The test has its own main and is linked directly against obj/libre2.a by
// task_support/run.sh target; it does not use gtest or the testing helpers.
//
// In addition to asserting the ledger's own invariants, every charge is
// cross-checked against an independent RecordingObserver that records the
// actual charge-site callbacks and a global allocation live-count used to
// check that failed constructions leave no allocated residue.

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "re2/re2.h"

using re2::CompileWorkObserver;
using re2::CompileWorkPhase;
using re2::CompileWorkStats;
using re2::RE2;

namespace {

std::atomic<int> g_checks{0};

#define CHECK(cond)                                                          \
  do {                                                                       \
    ++g_checks;                                                              \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                   \
      std::exit(1);                                                          \
    }                                                                        \
  } while (0)

#define CHECK_EQ(a, b) CHECK((a) == (b))

// ---------------------------------------------------------------------------
// Independent allocation observation: interpose the global allocator so the
// test can verify that a sequence of failed/successful constructions returns
// the live allocation count to its baseline (no leftover allocations).
// ---------------------------------------------------------------------------
std::atomic<long> g_live_allocations{0};

}  // namespace

void* operator new(std::size_t n) {
  void* p = std::malloc(n == 0 ? 1 : n);
  if (p == nullptr)
    throw std::bad_alloc();
  g_live_allocations.fetch_add(1, std::memory_order_relaxed);
  return p;
}

void* operator new[](std::size_t n) {
  return operator new(n);
}

void operator delete(void* p) noexcept {
  if (p != nullptr) {
    std::free(p);
    g_live_allocations.fetch_sub(1, std::memory_order_relaxed);
  }
}

void operator delete[](void* p) noexcept {
  operator delete(p);
}

namespace {

long LiveAllocations() {
  return g_live_allocations.load(std::memory_order_relaxed);
}

// Independent record of the charge sites.  Its counters are maintained
// through the observer callbacks, i.e. through a different code path than the
// ledger's own counters in RE2::compile_work().
struct WorkEvent {
  int kind;          // 0 = source bytes, 1 = Regexp node, 2 = walk visit,
                     // 3 = instruction slots
  uint64_t amount;
  int phase;
};

struct RecordingObserver : CompileWorkObserver {
  std::vector<WorkEvent> events;
  uint64_t obs_source_bytes = 0;
  uint64_t obs_nodes = 0;
  uint64_t obs_visits = 0;
  uint64_t obs_slots = 0;
  int denied = 0;
  CompileWorkPhase deny_phase = re2::kCompileWorkPhaseNone;
  uint64_t deny_charged = 0;
  uint64_t deny_request = 0;

  void OnSourceBytes(uint64_t bytes, CompileWorkPhase phase) override {
    obs_source_bytes += bytes;
    events.push_back({0, bytes, static_cast<int>(phase)});
  }
  void OnRegexpNode(CompileWorkPhase phase) override {
    ++obs_nodes;
    events.push_back({1, 1, static_cast<int>(phase)});
  }
  void OnWalkVisit(CompileWorkPhase phase) override {
    ++obs_visits;
    events.push_back({2, 1, static_cast<int>(phase)});
  }
  void OnInstSlots(uint64_t slots, CompileWorkPhase phase) override {
    obs_slots += slots;
    events.push_back({3, slots, static_cast<int>(phase)});
  }
  void OnLimitExceeded(CompileWorkPhase phase, uint64_t charged,
                       uint64_t request) override {
    ++denied;
    deny_phase = phase;
    deny_charged = charged;
    deny_request = request;
  }
};

struct RunResult {
  bool ok = false;
  int code = -1;
  CompileWorkStats work;
  uint64_t obs_source_bytes = 0;
  uint64_t obs_nodes = 0;
  uint64_t obs_visits = 0;
  uint64_t obs_slots = 0;
  int denied = 0;
  int deny_phase = 0;
};

// Constructs one RE2 with the given limit and optional independent observer.
// The RE2 is destroyed before this returns; the snapshot is copied out.
RunResult RunOnce(const std::string& pattern, uint64_t limit,
                  RecordingObserver* observer) {
  RE2::Options options;
  options.set_log_errors(false);
  options.set_compile_work_limit(limit);
  if (observer != nullptr)
    options.set_compile_work_observer(observer);
  RE2 re(pattern, options);

  RunResult result;
  result.ok = re.ok();
  result.code = static_cast<int>(re.error_code());
  result.work = re.compile_work();
  if (observer != nullptr) {
    result.obs_source_bytes = observer->obs_source_bytes;
    result.obs_nodes = observer->obs_nodes;
    result.obs_visits = observer->obs_visits;
    result.obs_slots = observer->obs_slots;
    result.denied = observer->denied;
    result.deny_phase = static_cast<int>(observer->deny_phase);
  }
  return result;
}

// Sum of event amounts strictly before the first event matching kind/phase.
// Returns UINT64_MAX if no such event exists.
uint64_t PrefixBeforeFirst(const std::vector<WorkEvent>& events, int kind,
                          int phase) {
  uint64_t cumulative = 0;
  for (const WorkEvent& e : events) {
    if (e.kind == kind && e.phase == phase)
      return cumulative;
    cumulative += e.amount;
  }
  return UINT64_MAX;
}

uint64_t Total(const CompileWorkStats& w) {
  return w.source_bytes + w.regexp_nodes + w.walk_visits + w.inst_slots;
}

// The main contract pattern: repetition, alternation, captures, character
// classes and UTF-8 (CJK range and a two-byte accented literal), plus an
// optional UTF-8 punctuation class.  Expected match/capture content below is
// written independently of the implementation.
const char* kPattern =
    "(([A-Za-z]{2,4})-(\\d{1,3})([一-龥]{2,3}|café)([!。]?))";

// Checks real matching semantics on a successfully constructed RE2.
void CheckMatchingSemantics(const std::string& pattern) {
  RE2::Options options;
  options.set_log_errors(false);
  options.set_compile_work_limit(UINT64_MAX);
  RE2 re(pattern, options);
  CHECK(re.ok());
  CHECK_EQ(re.NumberOfCapturingGroups(), 5);

  std::string whole, g2, g3, g4, g5;

  // Case 1: ASCII repetition/classes + CJK class + UTF-8 punctuation.
  CHECK(RE2::FullMatch("ab-42中文!", re, &whole, &g2, &g3, &g4, &g5));
  CHECK_EQ(whole, "ab-42中文!");
  CHECK_EQ(g2, "ab");
  CHECK_EQ(g3, "42");
  CHECK_EQ(g4, "中文");
  CHECK_EQ(g5, "!");

  // Case 2: maximal ASCII run, digits, literal UTF-8 alternative, absent
  // optional punctuation group (captured as empty string).
  CHECK(RE2::FullMatch("ABCD-7café", re, &whole, &g2, &g3, &g4, &g5));
  CHECK_EQ(g2, "ABCD");
  CHECK_EQ(g3, "7");
  CHECK_EQ(g4, "café");
  CHECK_EQ(g5, "");

  // Case 3: three digits, two CJK runes, U+3002 punctuation (3 UTF-8 bytes).
  CHECK(RE2::FullMatch("xy-999日本。", re, &whole, &g2, &g3, &g4, &g5));
  CHECK_EQ(g2, "xy");
  CHECK_EQ(g3, "999");
  CHECK_EQ(g4, "日本");
  CHECK_EQ(g5, "。");

  // Independent negative expectations.
  CHECK(!RE2::FullMatch("a-42中文!", re));       // letter run needs 2..4
  CHECK(!RE2::FullMatch("ab-42中!", re));       // CJK run needs 2..3
  CHECK(!RE2::FullMatch("ab-42中文!!", re));     // only one optional punct
  CHECK(!RE2::FullMatch("ab--42中文", re));      // missing digit run

  // Greedy counted repetition still captures the last repetition.
  RE2::Options rep_options;
  rep_options.set_log_errors(false);
  rep_options.set_compile_work_limit(UINT64_MAX);
  RE2 rep("(ab){2,4}", rep_options);
  CHECK(rep.ok());
  std::string capture;
  CHECK(RE2::FullMatch("ababab", rep, &capture));
  CHECK_EQ(capture, "ab");
  CHECK(!RE2::FullMatch("aba", rep));

  // Case-insensitive character class under the budget.
  RE2::Options ci_options;
  ci_options.set_log_errors(false);
  ci_options.set_compile_work_limit(UINT64_MAX);
  RE2 ci("(?i)([a-z]+)-([0-9]+)", ci_options);
  CHECK(ci.ok());
  std::string letters, digits;
  CHECK(RE2::FullMatch("AbC-12", ci, &letters, &digits));
  CHECK_EQ(letters, "AbC");  // capture preserves original text
  CHECK_EQ(digits, "12");

  // Leftmost match location is unchanged by budget mode.
  RE2::Options lm_options;
  lm_options.set_log_errors(false);
  lm_options.set_compile_work_limit(UINT64_MAX);
  RE2 lm("ab", lm_options);
  CHECK(lm.ok());
  std::string text = "xxab";
  re2::StringPiece submatch[1];
  CHECK(lm.Match(re2::StringPiece(text.data(), text.size()), 0, text.size(),
                 RE2::UNANCHORED, submatch, 1));
  CHECK_EQ(submatch[0].size(), 2u);
  CHECK(std::string(submatch[0].data(), submatch[0].size()) == "ab");
  CHECK(submatch[0].data() == text.data() + 2);

  // Embedded NUL in the matched text (regex uses the \x00 escape).
  RE2::Options nul_options;
  nul_options.set_log_errors(false);
  nul_options.set_compile_work_limit(UINT64_MAX);
  RE2 nul_escape("a\\x00b", nul_options);
  CHECK(nul_escape.ok());
  std::string nul_text("a\0b", 3);
  CHECK(RE2::FullMatch(re2::StringPiece(nul_text.data(), nul_text.size()),
                       nul_escape));

  // Raw embedded NUL inside the pattern itself.
  std::string nul_pattern("a\0b", 3);
  RE2 nul_raw(re2::StringPiece(nul_pattern.data(), nul_pattern.size()),
              nul_options);
  CHECK(nul_raw.ok());
  CHECK(RE2::FullMatch(re2::StringPiece(nul_text.data(), nul_text.size()),
                       nul_raw));

  // Matching and program-size accessors must not change the accounting.
  const uint64_t before = re.compile_work().total;
  CHECK(RE2::FullMatch("ab-42中文!", re));
  CHECK(re.ProgramSize() > 0);
  CHECK(re.ReverseProgramSize() > 0);  // already eager in budget mode
  CHECK_EQ(re.compile_work().total, before);
}

// The default-off path: limit 0 means unlimited AND all counts stay zero;
// the reverse program remains lazily compiled on first use.
void CheckDisabledByDefault() {
  RE2 plain(kPattern);  // default Options: compile_work_limit == 0
  CHECK(plain.ok());
  const CompileWorkStats& w = plain.compile_work();
  CHECK_EQ(w.source_bytes, 0u);
  CHECK_EQ(w.regexp_nodes, 0u);
  CHECK_EQ(w.walk_visits, 0u);
  CHECK_EQ(w.inst_slots, 0u);
  CHECK_EQ(w.total, 0u);
  CHECK_EQ(static_cast<int>(w.phase),
           static_cast<int>(re2::kCompileWorkPhaseNone));

  std::string whole, letters;
  CHECK(RE2::FullMatch("ab-42中文!", plain, &whole, &letters));
  CHECK_EQ(whole, "ab-42中文!");  // group 1 is the outer wrapping group
  CHECK_EQ(letters, "ab");        // group 2 is the letter run
  CHECK(plain.ProgramSize() > 0);
  CHECK(plain.ReverseProgramSize() > 0);  // triggers the lazy reverse compile
  CHECK_EQ(plain.compile_work().total, 0u);
}

// Syntax errors and the existing max_mem limit keep their codes even when a
// generous work budget is configured.
void CheckExistingErrorsStillWork() {
  RE2::Options big;
  big.set_log_errors(false);
  big.set_compile_work_limit(UINT64_MAX);

  RE2 missing_paren("(", big);
  CHECK(!missing_paren.ok());
  CHECK_EQ(missing_paren.error_code(), RE2::ErrorMissingParen);
  CHECK(missing_paren.error_code() != RE2::ErrorCompileWorkLimit);

  RE2 missing_bracket("[a-z", big);
  CHECK(!missing_bracket.ok());
  CHECK_EQ(missing_bracket.error_code(), RE2::ErrorMissingBracket);

  RE2 repeat_arg("*", big);
  CHECK(!repeat_arg.ok());
  CHECK_EQ(repeat_arg.error_code(), RE2::ErrorRepeatArgument);

  // Original memory cap: max_mem=2 leaves no room for the forward Prog.
  RE2::Options mem_options;
  mem_options.set_log_errors(false);
  mem_options.set_max_mem(2);
  mem_options.set_compile_work_limit(UINT64_MAX);
  RE2 too_large("[a-z]+", mem_options);
  CHECK(!too_large.ok());
  CHECK_EQ(too_large.error_code(), RE2::ErrorPatternTooLarge);

  // Same memory error without any work budget (the baseline behavior).
  RE2::Options mem_default;
  mem_default.set_log_errors(false);
  mem_default.set_max_mem(2);
  RE2 too_large_default("[a-z]+", mem_default);
  CHECK(!too_large_default.ok());
  CHECK_EQ(too_large_default.error_code(), RE2::ErrorPatternTooLarge);
}

// Sequential interleaving: a successful budgeted RE2 stays usable while many
// failing and succeeding constructions for other objects come and go.
void CheckSequentialInterleaving(const std::string& pattern, uint64_t w) {
  RE2::Options keep_options;
  keep_options.set_log_errors(false);
  keep_options.set_compile_work_limit(w);  // exactly the measured W
  RE2 keep(pattern, keep_options);
  CHECK(keep.ok());
  CHECK_EQ(keep.compile_work().total, w);

  for (int i = 0; i < 8; ++i) {
    RunResult failed = RunOnce(pattern, 1, nullptr);
    CHECK(!failed.ok);
    CHECK_EQ(failed.code, static_cast<int>(RE2::ErrorCompileWorkLimit));

    RunResult ok = RunOnce(pattern, w, nullptr);
    CHECK(ok.ok);
    CHECK_EQ(ok.work.total, w);

    // The long-lived successful object keeps matching throughout.
    CHECK(RE2::FullMatch("ab-42中文!", keep));
  }
}

// Concurrent construction of independent RE2 objects: the ledger is
// per-object with no global/thread-local state.
void CheckThreadedInterleaving(const std::string& pattern, uint64_t w) {
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&pattern, w, t]() {
      for (int i = 0; i < 12; ++i) {
        RunResult ok = RunOnce(pattern, w, nullptr);
        CHECK(ok.ok);
        CHECK_EQ(ok.work.total, w);

        RE2::Options options;
        options.set_log_errors(false);
        options.set_compile_work_limit(w);
        RE2 re(pattern, options);
        CHECK(re.ok());
        if (t % 2 == 0) {
          CHECK(RE2::FullMatch("ab-42中文!", re));
        } else {
          CHECK(RE2::FullMatch("ABCD-7café", re));
        }

        RunResult failed = RunOnce(pattern, w - 1, nullptr);
        CHECK(!failed.ok);
        CHECK_EQ(failed.code, static_cast<int>(RE2::ErrorCompileWorkLimit));
      }
    });
  }
  for (std::thread& thread : threads)
    thread.join();
}

// After a run of failures at every phase plus a syntax and a memory error,
// constructing a normal budgeted RE2 must succeed and the global live
// allocation count must return to its baseline (no leftover allocations).
void CheckFailureThenSuccessAndNoResidue(const std::string& pattern,
                                         uint64_t b_parse, uint64_t b_simplify,
                                         uint64_t b_forward,
                                         uint64_t b_reverse, uint64_t w) {
  const long baseline = LiveAllocations();

  // Deterministic phase-exhaustion constructions (each RE2 is destroyed at
  // the end of RunOnce).
  RunResult p = RunOnce(pattern, b_parse, nullptr);
  CHECK(!p.ok && p.code == RE2::ErrorCompileWorkLimit);
  RunResult s = RunOnce(pattern, b_simplify, nullptr);
  CHECK(!s.ok && s.code == RE2::ErrorCompileWorkLimit);
  RunResult f = RunOnce(pattern, b_forward, nullptr);
  CHECK(!f.ok && f.code == RE2::ErrorCompileWorkLimit);
  RunResult r = RunOnce(pattern, b_reverse, nullptr);
  CHECK(!r.ok && r.code == RE2::ErrorCompileWorkLimit);

  RunResult wminus = RunOnce(pattern, w - 1, nullptr);
  CHECK(!wminus.ok);
  CHECK_EQ(wminus.code, static_cast<int>(RE2::ErrorCompileWorkLimit));

  RunResult tiny = RunOnce(pattern, 1, nullptr);
  CHECK(!tiny.ok);
  CHECK_EQ(tiny.code, static_cast<int>(RE2::ErrorCompileWorkLimit));

  RunResult syntax = RunOnce("(", UINT64_MAX, nullptr);
  CHECK(!syntax.ok);
  CHECK_EQ(syntax.code, static_cast<int>(RE2::ErrorMissingParen));

  RE2::Options mem_options;
  mem_options.set_log_errors(false);
  mem_options.set_max_mem(2);
  mem_options.set_compile_work_limit(UINT64_MAX);
  {
    RE2 too_large("[a-z]+", mem_options);
    CHECK(!too_large.ok());
    CHECK_EQ(too_large.error_code(), RE2::ErrorPatternTooLarge);
  }

  // A normal construction after all the failures.
  RunResult recovered = RunOnce(pattern, w, nullptr);
  CHECK(recovered.ok);
  CHECK_EQ(recovered.work.total, w);

  const long after = LiveAllocations();
  CHECK_EQ(after, baseline);
}

}  // namespace

int main() {
  const std::string pattern = kPattern;

  // -------------------------------------------------------------------------
  // 1. Real matching semantics on a budgeted construction.
  // -------------------------------------------------------------------------
  CheckMatchingSemantics(pattern);
  CheckDisabledByDefault();
  CheckExistingErrorsStillWork();

  // -------------------------------------------------------------------------
  // 2. Obtain the successful consumption W for the contract pattern using a
  //    UINT64_MAX budget, with an independent observer recording every
  //    charge at the actual work site.
  // -------------------------------------------------------------------------
  RecordingObserver wobs;
  RunResult wresult = RunOnce(pattern, UINT64_MAX, &wobs);
  CHECK(wresult.ok);
  CHECK_EQ(wresult.code, static_cast<int>(RE2::NoError));

  const CompileWorkStats& w = wresult.work;
  CHECK_EQ(static_cast<int>(w.phase),
           static_cast<int>(re2::kCompileWorkPhaseDone));
  CHECK(w.source_bytes == pattern.size());
  CHECK(w.regexp_nodes > 0);
  CHECK(w.walk_visits > 0);
  CHECK(w.inst_slots > 0);
  CHECK_EQ(w.total, Total(w));

  // The observer's independent tallies must agree with the ledger counters
  // at every category (separate bookkeeping paths).
  CHECK_EQ(wobs.obs_source_bytes, w.source_bytes);
  CHECK_EQ(wobs.obs_nodes, w.regexp_nodes);
  CHECK_EQ(wobs.obs_visits, w.walk_visits);
  CHECK_EQ(wobs.obs_slots, w.inst_slots);
  // One event per source charge, per node creation, per walker entry and per
  // AllocInst call (a single call may allocate n slots, hence the slot
  // amounts are summed separately below).
  uint64_t event_slot_calls = 0;
  uint64_t event_slot_sum = 0;
  int phase_seen[6] = {0, 0, 0, 0, 0, 0};
  for (const WorkEvent& e : wobs.events) {
    if (e.kind == 3) {
      ++event_slot_calls;
      event_slot_sum += e.amount;
    }
    if (e.phase >= 0 && e.phase <= 5)
      phase_seen[e.phase] = 1;
  }
  CHECK_EQ(wobs.events.size(),
           static_cast<std::size_t>(1 + w.regexp_nodes + w.walk_visits +
                                    event_slot_calls));
  CHECK_EQ(event_slot_sum, w.inst_slots);
  CHECK(phase_seen[re2::kCompileWorkPhaseParse]);
  CHECK(phase_seen[re2::kCompileWorkPhaseSimplify]);
  CHECK(phase_seen[re2::kCompileWorkPhaseForward]);
  CHECK(phase_seen[re2::kCompileWorkPhaseReverse]);
  CHECK_EQ(wobs.denied, 0);

  const uint64_t W = w.total;

  // Determinism: a second generous-budget construction reports the same W and
  // the same four components.
  RecordingObserver wobs2;
  RunResult wresult2 = RunOnce(pattern, UINT64_MAX, &wobs2);
  CHECK(wresult2.ok);
  CHECK_EQ(wresult2.work.source_bytes, w.source_bytes);
  CHECK_EQ(wresult2.work.regexp_nodes, w.regexp_nodes);
  CHECK_EQ(wresult2.work.walk_visits, w.walk_visits);
  CHECK_EQ(wresult2.work.inst_slots, w.inst_slots);
  CHECK_EQ(wresult2.work.total, W);

  // -------------------------------------------------------------------------
  // 3. W itself succeeds exactly; W-1 fails with the new error and retains
  //    all completed charges (no wraparound, no rollback).
  // -------------------------------------------------------------------------
  RunResult exact = RunOnce(pattern, W, nullptr);
  CHECK(exact.ok);
  CHECK_EQ(exact.work.total, W);

  RecordingObserver wm1obs;
  RunResult wm1 = RunOnce(pattern, W - 1, &wm1obs);
  CHECK(!wm1.ok);
  CHECK_EQ(wm1.code, static_cast<int>(RE2::ErrorCompileWorkLimit));
  CHECK(wm1.work.total < W);
  CHECK_EQ(wm1.work.total, Total(wm1.work));
  CHECK(wm1obs.denied == 1);
  CHECK_EQ(wm1obs.deny_charged, wm1.work.total);
  // The denied charge is the final charge of the deterministic sequence
  // (the last reverse-round slot allocation for this unanchored pattern);
  // every earlier charge fits inside W-1.
  CHECK_EQ(wm1.work.total, W - wobs.events.back().amount);
  CHECK(wm1.work.phase == re2::kCompileWorkPhaseForward ||
        wm1.work.phase == re2::kCompileWorkPhaseReverse ||
        wm1.work.phase == re2::kCompileWorkPhaseSimplify ||
        wm1.work.phase == re2::kCompileWorkPhaseParse);
  // The failing run's observer tallies independently match its snapshot.
  CHECK_EQ(wm1obs.obs_source_bytes, wm1.work.source_bytes);
  CHECK_EQ(wm1obs.obs_nodes, wm1.work.regexp_nodes);
  CHECK_EQ(wm1obs.obs_visits, wm1.work.walk_visits);
  CHECK_EQ(wm1obs.obs_slots, wm1.work.inst_slots);

  // Exhaustive quota contract for this pattern: every limit in [1, W-1]
  // must be rejected, L=0 is the disabled path (zero counts) and L>=W
  // succeeds.  This also walks every possible denial site.
  for (uint64_t limit = 0; limit <= W + 2; ++limit) {
    RunResult r = RunOnce(pattern, limit, nullptr);
    if (limit == 0) {
      CHECK(r.ok);
      CHECK_EQ(r.work.total, 0u);
    } else if (limit < W) {
      CHECK(!r.ok);
      CHECK_EQ(r.code, static_cast<int>(RE2::ErrorCompileWorkLimit));
      CHECK(r.work.total <= limit);
      CHECK_EQ(r.work.total, Total(r.work));
    } else {
      CHECK(r.ok);
      CHECK_EQ(r.work.total, W);
    }
  }

  // -------------------------------------------------------------------------
  // 4. Phase-specific exhaustion examples derived from the independent trace:
  //    budgets equal to the cumulative charge just before the first charge
  //    of each phase must fail in exactly that phase, with retained total
  //    equal to the budget.  The reverse boundary proves the single shared
  //    ledger is not reset when the reverse round starts.
  // -------------------------------------------------------------------------
  const uint64_t b_parse = PrefixBeforeFirst(
      wobs.events, /*node*/ 1, re2::kCompileWorkPhaseParse);
  const uint64_t b_simplify = PrefixBeforeFirst(
      wobs.events, /*visit*/ 2, re2::kCompileWorkPhaseSimplify);
  const uint64_t b_forward = PrefixBeforeFirst(
      wobs.events, /*visit*/ 2, re2::kCompileWorkPhaseForward);
  const uint64_t b_reverse = PrefixBeforeFirst(
      wobs.events, /*visit*/ 2, re2::kCompileWorkPhaseReverse);
  CHECK(b_parse != UINT64_MAX);
  CHECK(b_simplify != UINT64_MAX);
  CHECK(b_forward != UINT64_MAX);
  CHECK(b_reverse != UINT64_MAX);
  CHECK(b_parse < b_simplify);
  CHECK(b_simplify < b_forward);
  CHECK(b_forward < b_reverse);
  CHECK(b_reverse < W);

  struct PhaseCase {
    uint64_t budget;
    CompileWorkPhase expected;
    const char* name;
  };
  const PhaseCase cases[] = {
      {b_parse, re2::kCompileWorkPhaseParse, "Parse"},
      {b_simplify, re2::kCompileWorkPhaseSimplify, "Simplify"},
      {b_forward, re2::kCompileWorkPhaseForward, "Forward"},
      {b_reverse, re2::kCompileWorkPhaseReverse, "Reverse"},
  };
  for (const PhaseCase& tc : cases) {
    RecordingObserver obs;
    RunResult r = RunOnce(pattern, tc.budget, &obs);
    CHECK(!r.ok);
    CHECK_EQ(r.code, static_cast<int>(RE2::ErrorCompileWorkLimit));
    CHECK_EQ(static_cast<int>(r.work.phase), static_cast<int>(tc.expected));
    CHECK_EQ(r.work.total, tc.budget);
    CHECK_EQ(obs.denied, 1);
    CHECK_EQ(static_cast<int>(obs.deny_phase), static_cast<int>(tc.expected));
    // Independent observer bookkeeping matches the retained snapshot.
    CHECK_EQ(obs.obs_source_bytes, r.work.source_bytes);
    CHECK_EQ(obs.obs_nodes, r.work.regexp_nodes);
    CHECK_EQ(obs.obs_visits, r.work.walk_visits);
    CHECK_EQ(obs.obs_slots, r.work.inst_slots);
    std::printf("phase exhaustion %-8s budget=%llu retained=%llu OK\n",
                tc.name, (unsigned long long)tc.budget,
                (unsigned long long)r.work.total);
  }

  // The reverse boundary is strictly beyond all forward-round work and still
  // fails in Reverse: no quota is regained between rounds.
  {
    RunResult r = RunOnce(pattern, b_reverse, nullptr);
    CHECK_EQ(static_cast<int>(r.work.phase),
             static_cast<int>(re2::kCompileWorkPhaseReverse));
    CHECK(r.work.walk_visits > w.walk_visits / 2);
  }

  // -------------------------------------------------------------------------
  // 5. Extreme quotas and the uint64_t upper bound.
  // -------------------------------------------------------------------------
  RunResult tiny1 = RunOnce(pattern, 1, nullptr);
  CHECK(!tiny1.ok);
  CHECK_EQ(tiny1.code, static_cast<int>(RE2::ErrorCompileWorkLimit));
  CHECK_EQ(static_cast<int>(tiny1.work.phase),
           static_cast<int>(re2::kCompileWorkPhaseParse));
  CHECK_EQ(tiny1.work.total, 0u);  // the 58-byte source charge was denied

  RunResult source_exact = RunOnce(pattern, pattern.size(), nullptr);
  CHECK(!source_exact.ok);
  CHECK_EQ(source_exact.code, static_cast<int>(RE2::ErrorCompileWorkLimit));
  CHECK_EQ(static_cast<int>(source_exact.work.phase),
           static_cast<int>(re2::kCompileWorkPhaseParse));
  CHECK_EQ(source_exact.work.source_bytes, pattern.size());
  CHECK_EQ(source_exact.work.total, pattern.size());

  RunResult max_u64 = RunOnce("(a|b|c){1,20}", UINT64_MAX, nullptr);
  CHECK(max_u64.ok);
  CHECK(max_u64.work.total > 0);
  CHECK_EQ(max_u64.work.total, Total(max_u64.work));

  // A one-byte pattern with a tiny ladder exercises parse-stage charges.
  for (uint64_t limit = 0; limit <= 20; ++limit) {
    RunResult r = RunOnce("a", limit, nullptr);
    if (limit == 0) {
      CHECK(r.ok);
      CHECK_EQ(r.work.total, 0u);
    } else {
      // W("a") == 19 in this implementation; anything below W rejects.
      if (limit < 19) {
        CHECK(!r.ok);
        CHECK_EQ(r.code, static_cast<int>(RE2::ErrorCompileWorkLimit));
      } else {
        CHECK(r.ok);
      }
    }
  }

  // -------------------------------------------------------------------------
  // 6. Interleaved and concurrent construction.
  // -------------------------------------------------------------------------
  CheckSequentialInterleaving(pattern, W);
  CheckThreadedInterleaving(pattern, W);

  // -------------------------------------------------------------------------
  // 7. Failures at every phase + syntax/memory errors, then a normal
  //    construction, with allocation-residue checking.
  // -------------------------------------------------------------------------
  CheckFailureThenSuccessAndNoResidue(
      pattern, b_parse, b_simplify, b_forward, b_reverse, W);

  std::printf("COMPILE_WORK_CONTRACT_OK checks=%d W=%llu "
              "src=%llu nodes=%llu visits=%llu slots=%llu live_allocs=%ld\n",
              g_checks.load(), (unsigned long long)W,
              (unsigned long long)w.source_bytes,
              (unsigned long long)w.regexp_nodes,
              (unsigned long long)w.walk_visits,
              (unsigned long long)w.inst_slots, LiveAllocations());
  return 0;
}
