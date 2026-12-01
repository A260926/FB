// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.
//
// Contract test for the deterministic compile-work budget
// (RE2::Options::set_compile_work_limit / RE2::compile_work).
//
// This test has its own main and deliberately avoids util/test.h, so it can
// be built and run on its own against libre2.a.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "re2/prog.h"
#include "re2/re2.h"
#include "re2/regexp.h"

using re2::CompileWork;
using re2::Prog;
using re2::Regexp;
using re2::RegexpStatus;
using re2::StringPiece;
using re2::CompileWorkBudget;
using re2::CompilePhase;
using re2::kCompilePhaseDone;
using re2::kCompilePhaseForward;
using re2::kCompilePhaseSimplify;
using re2::kCompilePhaseNone;
using re2::kCompilePhaseParse;
using re2::kCompilePhaseReverse;

namespace {

int g_failures = 0;

#define CHECK_TRUE(cond)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__,     \
              #cond);                                                        \
      g_failures++;                                                          \
    }                                                                        \
  } while (0)

// ---------------------------------------------------------------------------
// Independent observation of heap allocations, to check that failed
// constructions do not leave anything behind.
// ---------------------------------------------------------------------------

std::atomic<long long> g_live_allocations(0);

void* CountedAlloc(size_t n) {
  void* p = malloc(n == 0 ? 1 : n);
  if (p != NULL)
    g_live_allocations.fetch_add(1, std::memory_order_relaxed);
  return p;
}

void CountedFree(void* p) {
  if (p != NULL) {
    g_live_allocations.fetch_sub(1, std::memory_order_relaxed);
    free(p);
  }
}

}  // namespace

void* operator new(size_t n) { return CountedAlloc(n); }
void* operator new[](size_t n) { return CountedAlloc(n); }
void operator delete(void* p) noexcept { CountedFree(p); }
void operator delete[](void* p) noexcept { CountedFree(p); }
void operator delete(void* p, size_t) noexcept { CountedFree(p); }
void operator delete[](void* p, size_t) noexcept { CountedFree(p); }

namespace {

long long LiveAllocations() {
  return g_live_allocations.load(std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------
// Helpers.
// ---------------------------------------------------------------------------

RE2::Options QuietOptions() {
  RE2::Options o;
  o.set_log_errors(false);
  return o;
}

// Constructs with an effectively unlimited budget and asserts success,
// returning the work consumed.  ~0ull is the largest representable limit;
// a pattern this test uses can never come close to exhausting it.
CompileWork SuccessWork(const std::string& pattern) {
  RE2::Options o = QuietOptions();
  o.set_compile_work_limit(~0ull);
  RE2 re(pattern, o);
  CHECK_TRUE(re.ok());
  if (!re.ok()) {
    fprintf(stderr, "  pattern failed: %s (%d)\n", pattern.c_str(),
            re.error_code());
    return CompileWork();
  }
  return re.compile_work();
}

void CheckTotalInvariant(const CompileWork& w) {
  CHECK_TRUE(w.total == w.source_bytes + w.regexp_nodes + w.walk_visits +
                            w.inst_slots);
}

// Independent recomputation: run the four construction stages separately,
// each with its own ledger, and add up what they report.  This verifies the
// aggregate against real work rather than against its own components.
struct ReplayedWork {
  uint64_t source_bytes;
  uint64_t regexp_nodes;
  uint64_t walk_visits;
  uint64_t inst_slots;
  uint64_t total;
};

ReplayedWork ReplayStages(const std::string& pattern) {
  RE2::Options o = QuietOptions();
  Regexp::ParseFlags flags =
      static_cast<Regexp::ParseFlags>(o.ParseFlags());

  ReplayedWork r = {0, 0, 0, 0, 0};

  // Parse stage (and prefix handling, which also lives here).
  CompileWorkBudget bparse(~0ull);
  RegexpStatus status;
  Regexp* tree = Regexp::Parse(StringPiece(pattern), flags, &status, &bparse);
  CHECK_TRUE(tree != NULL);
  if (tree == NULL)
    return r;
  r.source_bytes += static_cast<uint64_t>(pattern.size());

  std::string prefix;
  bool foldcase = false;
  Regexp* suffix = NULL;
  CompileWorkBudget bprefix(~0ull);
  bool had_prefix =
      tree->RequiredPrefix(&prefix, &foldcase, &suffix, &bprefix);
  if (!had_prefix)
    suffix = tree->Incref();

  // Forward stage.
  CompileWorkBudget bforward(~0ull);
  Prog* fprog = suffix->CompileToProg(o.max_mem() * 2 / 3, &bforward);
  CHECK_TRUE(fprog != NULL);

  // Reverse stage.
  CompileWorkBudget breverse(~0ull);
  Prog* rprog = suffix->CompileToReverseProg(o.max_mem() / 3, &breverse);
  CHECK_TRUE(rprog != NULL);

  CompileWork parse = bparse.Snapshot();
  CompileWork prefix_work = bprefix.Snapshot();
  CompileWork forward = bforward.Snapshot();
  CompileWork reverse = breverse.Snapshot();

  r.regexp_nodes = parse.regexp_nodes + prefix_work.regexp_nodes +
                   forward.regexp_nodes + reverse.regexp_nodes;
  r.walk_visits = parse.walk_visits + prefix_work.walk_visits +
                  forward.walk_visits + reverse.walk_visits;
  r.inst_slots = parse.inst_slots + prefix_work.inst_slots +
                 forward.inst_slots + reverse.inst_slots;
  r.total = r.source_bytes + r.regexp_nodes + r.walk_visits + r.inst_slots;

  delete fprog;
  delete rprog;
  suffix->Decref();
  tree->Decref();
  return r;
}

// ---------------------------------------------------------------------------
// 1. Successful construction, matching, and independent expected values.
// ---------------------------------------------------------------------------

void TestExactCountsForSimplePatterns() {
  // These counts are derived by hand from the documented formulas:
  //   "abc"  source 3; parser creates three literal nodes (the literal
  //          string is built by mutating the first one); simplification
  //          walks the single-node tree twice and the compiler once per
  //          direction; instructions: fail + 3 byte ranges + match + the
  //          unanchored ".*?" (byte range + alt) = 7 per direction.
  //   "a"    source 1; two parser nodes (literal + "|" marker); same walk
  //          pattern; instructions: fail + byte range + match + .*? = 5.
  //   ""     source 0; two parser nodes (empty match + "|" marker); same
  //          walk pattern; 5 instructions per direction.
  struct Exact {
    const char* pattern;
    uint64_t source_bytes;
    uint64_t regexp_nodes;
    uint64_t walk_visits;
    uint64_t inst_slots;
    uint64_t total;
  } kExact[] = {
      {"abc", 3, 3, 6, 14, 26},
      {"a", 1, 2, 6, 10, 19},
      {"", 0, 2, 6, 10, 18},
  };

  for (const Exact& e : kExact) {
    CompileWork w = SuccessWork(e.pattern);
    CheckTotalInvariant(w);
    CHECK_TRUE(w.source_bytes == e.source_bytes);
    CHECK_TRUE(w.regexp_nodes == e.regexp_nodes);
    CHECK_TRUE(w.walk_visits == e.walk_visits);
    CHECK_TRUE(w.inst_slots == e.inst_slots);
    CHECK_TRUE(w.total == e.total);
    CHECK_TRUE(w.phase == kCompilePhaseDone);

    // The independent replay must agree with every category.
    ReplayedWork r = ReplayStages(e.pattern);
    CHECK_TRUE(w.source_bytes == r.source_bytes);
    CHECK_TRUE(w.regexp_nodes == r.regexp_nodes);
    CHECK_TRUE(w.walk_visits == r.walk_visits);
    CHECK_TRUE(w.inst_slots == r.inst_slots);
    CHECK_TRUE(w.total == r.total);
  }
}

void TestReplayMatchesEveryCategory() {
  // Repetition, alternation, captures, character classes and UTF-8.
  const char* patterns[] = {
      "(ab){2,4}",
      "(a)(b)",
      "a|b",
      "[a-z]+",
      "\\x{263a}+",
      "(?i)[a-z]{3}\\d+",
      "((ab){2,4}|[0-9]+)-(\\x{263a}+)",
      "a(b|c)*d[0-9]",
      "(?:foo|bar|baz)+",
  };
  for (const char* p : patterns) {
    CompileWork w = SuccessWork(p);
    CheckTotalInvariant(w);
    ReplayedWork r = ReplayStages(p);
    CHECK_TRUE(w.source_bytes == r.source_bytes);
    CHECK_TRUE(w.regexp_nodes == r.regexp_nodes);
    CHECK_TRUE(w.walk_visits == r.walk_visits);
    CHECK_TRUE(w.inst_slots == r.inst_slots);
    CHECK_TRUE(w.total == r.total);
  }
}

struct MatchCase {
  const char* pattern;
  const char* text;
  bool full;
  // Expected submatches (from the original semantics), or NULL to just
  // check the boolean result.
  int nsub;
  const char* sub[3];
};

void TestMatchingSemanticsPreserved() {
  const MatchCase cases[] = {
      // Repetition and captures.
      {"(ab){2,4}", "ababab", true, 1, {"ab"}},
      {"(ab){2,4}", "aba", true, 0, {NULL}},
      {"(ab){2,4}", "xxababyy", false, 1, {"ab"}},
      // Alternation: leftmost-first must not become leftmost-longest.
      {"(a|ab)", "ab", false, 1, {"a"}},
      {"(a|ab)(c|bcd)", "abcd", true, 2, {"a", "bcd"}},
      // Character class.
      {"([a-z]+)", "abcDEF", false, 1, {"abc"}},
      {"([^0-9]+)", "12ab34", false, 1, {"ab"}},
      // UTF-8: multi-byte runes are one character.
      {"(\\x{263a}+)([0-9a-f]{2})", "\xe2\x98\xba\xe2\x98\xba" "1f", true, 2,
       {"\xe2\x98\xba\xe2\x98\xba", "1f"}},
      // Combination.
      {"((ab){2,4}|[0-9]+)-(\\x{263a}+)", "ababab-\xe2\x98\xba\xe2\x98\xba",
       true, 3, {"ababab", "ab", "\xe2\x98\xba\xe2\x98\xba"}},
      {"((ab){2,4}|[0-9]+)-(\\x{263a}+)", "12345-\xe2\x98\xba", true, 3,
       {"12345", "", "\xe2\x98\xba"}},
      // Embedded NUL in the pattern and text.
      {NULL, NULL, false, 0, {NULL}},
  };

  for (const MatchCase& c : cases) {
    if (c.pattern == NULL)
      continue;
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(~0ull);
    RE2 re(c.pattern, o);
    CHECK_TRUE(re.ok());
    if (!re.ok())
      continue;

    if (c.nsub == 0) {
      bool got = c.full ? RE2::FullMatch(c.text, re)
                        : RE2::PartialMatch(c.text, re);
      CHECK_TRUE(got == false);
      continue;
    }

    std::string s0, s1, s2;
    bool got;
    if (c.nsub == 1) {
      got = c.full ? RE2::FullMatch(c.text, re, &s0)
                   : RE2::PartialMatch(c.text, re, &s0);
    } else if (c.nsub == 2) {
      got = c.full ? RE2::FullMatch(c.text, re, &s0, &s1)
                   : RE2::PartialMatch(c.text, re, &s0, &s1);
    } else {
      got = c.full ? RE2::FullMatch(c.text, re, &s0, &s1, &s2)
                   : RE2::PartialMatch(c.text, re, &s0, &s1, &s2);
    }
    CHECK_TRUE(got);
    CHECK_TRUE(s0 == c.sub[0]);
    if (c.nsub >= 2)
      CHECK_TRUE(s1 == c.sub[1]);
    if (c.nsub >= 3)
      CHECK_TRUE(s2 == c.sub[2]);

    // Match the same pattern without the budget and require identical
    // results, proving the budgeted path did not change semantics.
    RE2 plain(c.pattern, QuietOptions());
    CHECK_TRUE(plain.ok());
    std::string p0, p1, p2;
    bool got_plain;
    if (c.nsub == 1) {
      got_plain = c.full ? RE2::FullMatch(c.text, plain, &p0)
                         : RE2::PartialMatch(c.text, plain, &p0);
    } else if (c.nsub == 2) {
      got_plain = c.full ? RE2::FullMatch(c.text, plain, &p0, &p1)
                         : RE2::PartialMatch(c.text, plain, &p0, &p1);
    } else {
      got_plain = c.full ? RE2::FullMatch(c.text, plain, &p0, &p1, &p2)
                         : RE2::PartialMatch(c.text, plain, &p0, &p1, &p2);
    }
    CHECK_TRUE(got == got_plain);
    CHECK_TRUE(p0 == s0);
    if (c.nsub >= 2)
      CHECK_TRUE(p1 == s1);
    if (c.nsub >= 3)
      CHECK_TRUE(p2 == s2);
  }

  // Embedded NUL, using explicit lengths (string literals would truncate).
  {
    std::string pattern("a\0b", 3);
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(~0ull);
    RE2 re(StringPiece(pattern.data(), pattern.size()), o);
    CHECK_TRUE(re.ok());
    CHECK_TRUE(re.pattern().size() == 3);
    std::string text("xa\0by", 5);
    CHECK_TRUE(RE2::PartialMatch(StringPiece(text.data(), text.size()), re));
    std::string exact("a\0b", 3);
    CHECK_TRUE(RE2::FullMatch(StringPiece(exact.data(), exact.size()), re));
  }
}

// ---------------------------------------------------------------------------
// 2. Exact boundary: W succeeds, W-1 fails, for the same pattern.
// ---------------------------------------------------------------------------

void TestExactBoundary(const char* pattern) {
  CompileWork w = SuccessWork(pattern);
  uint64_t W = w.total;
  CHECK_TRUE(W > 0);

  // W succeeds and reports exactly W.
  {
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(W);
    RE2 re(pattern, o);
    CHECK_TRUE(re.ok());
    CHECK_TRUE(re.compile_work().total == W);
    CheckTotalInvariant(re.compile_work());
  }

  // W-1 fails in the reverse phase (the last stage) and reports W-1, i.e.
  // every unit was spent and none was re-granted.
  {
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(W - 1);
    RE2 re(pattern, o);
    CHECK_TRUE(!re.ok());
    CHECK_TRUE(re.error_code() == RE2::ErrorCompileWorkLimit);
    CHECK_TRUE(re.compile_work().phase == kCompilePhaseReverse);
    CHECK_TRUE(re.compile_work().total == W - 1);
    CheckTotalInvariant(re.compile_work());
    // Matching on a failed object must not crash or succeed.
    CHECK_TRUE(!RE2::PartialMatch("whatever", re));
    CHECK_TRUE(re.ProgramSize() == -1);
    CHECK_TRUE(re.ReverseProgramSize() == -1);
  }
}

void TestBoundaries() {
  TestExactBoundary("(ab){2,4}");
  TestExactBoundary("x{2,5}");
  TestExactBoundary("(a)(b)|c[0-9]");
  TestExactBoundary("\\x{263a}+");
  TestExactBoundary("a(b|c)*d");
}

// ---------------------------------------------------------------------------
// 3. Each stage can be the one that exhausts, and stages are reported.
// ---------------------------------------------------------------------------

void TestStageExhaustion() {
  const char* pattern = "(ab){2,4}";
  CompileWork w = SuccessWork(pattern);
  CHECK_TRUE(w.total > w.source_bytes);

  // Parse: allow the source bytes but not the first node.
  {
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(w.source_bytes);
    RE2 re(pattern, o);
    CHECK_TRUE(!re.ok());
    CHECK_TRUE(re.error_code() == RE2::ErrorCompileWorkLimit);
    CHECK_TRUE(re.compile_work().phase == kCompilePhaseParse);
    CHECK_TRUE(re.compile_work().source_bytes == w.source_bytes);
    CHECK_TRUE(re.compile_work().regexp_nodes == 0);
    CHECK_TRUE(re.compile_work().walk_visits == 0);
    CHECK_TRUE(re.compile_work().inst_slots == 0);
  }

  // Simplify: enough for parse, not for forward simplification.
  {
    // Find the exact crossover by scanning down from W.  Different stages
    // report distinct phases; we require that all four appear.
    bool saw_parse = false, saw_simplify = false, saw_forward = false,
         saw_reverse = false;
    for (uint64_t limit = w.total; limit > 0; limit--) {
      RE2::Options o = QuietOptions();
      o.set_compile_work_limit(limit);
      RE2 re(pattern, o);
      if (re.ok())
        continue;
      CompileWork f = re.compile_work();
      CHECK_TRUE(re.error_code() == RE2::ErrorCompileWorkLimit);
      CHECK_TRUE(f.total <= limit);
      CheckTotalInvariant(f);
      switch (f.phase) {
        case kCompilePhaseParse:
          saw_parse = true;
          // Nothing beyond the source charge may have happened.
          CHECK_TRUE(f.regexp_nodes <= w.regexp_nodes);
          break;
        case kCompilePhaseSimplify:
          saw_simplify = true;
          break;
        case kCompilePhaseForward:
          saw_forward = true;
          break;
        case kCompilePhaseReverse:
          saw_reverse = true;
          break;
        default:
          CHECK_TRUE(false);
          break;
      }
      // Counts never exceed the successful run's counts for a prefix of
      // construction, and no category is ever re-credited.
      CHECK_TRUE(f.source_bytes <= w.source_bytes);
      CHECK_TRUE(f.regexp_nodes <= w.regexp_nodes);
      CHECK_TRUE(f.walk_visits <= w.walk_visits);
      CHECK_TRUE(f.inst_slots <= w.inst_slots);
    }
    CHECK_TRUE(saw_parse);
    CHECK_TRUE(saw_simplify);
    CHECK_TRUE(saw_forward);
    CHECK_TRUE(saw_reverse);
  }
}

// Prove that reaching the reverse phase does not re-grant any budget: the
// forward-only work is strictly less than W, and W-1 fails only because the
// reverse phase wants the remaining unit.
void TestNoRecreditAtReverse() {
  const char* patterns[] = {"(ab){2,4}", "(a)(b)|(c)(d)", "x{2,5}"};
  for (const char* pattern : patterns) {
    CompileWork w = SuccessWork(pattern);

    // Forward-only work: replay parse+prefix+forward with separate ledgers.
    RE2::Options o = QuietOptions();
    Regexp::ParseFlags flags =
        static_cast<Regexp::ParseFlags>(o.ParseFlags());
    CompileWorkBudget bp(~0ull);
    RegexpStatus st;
    Regexp* tree = Regexp::Parse(StringPiece(pattern), flags, &st, &bp);
    CHECK_TRUE(tree != NULL);
    if (tree == NULL)
      continue;
    std::string prefix;
    bool fold = false;
    Regexp* suffix = NULL;
    CompileWorkBudget bpre(~0ull);
    if (!tree->RequiredPrefix(&prefix, &fold, &suffix, &bpre))
      suffix = tree->Incref();
    CompileWorkBudget bf(~0ull);
    Prog* fp = suffix->CompileToProg(o.max_mem() * 2 / 3, &bf);
    CHECK_TRUE(fp != NULL);
    CompileWork p = bp.Snapshot();
    CompileWork pre = bpre.Snapshot();
    CompileWork f = bf.Snapshot();
    uint64_t forward_total =
        static_cast<uint64_t>(strlen(pattern)) + p.regexp_nodes +
        p.walk_visits + p.inst_slots + pre.regexp_nodes + pre.walk_visits +
        pre.inst_slots + f.regexp_nodes + f.walk_visits + f.inst_slots;

    // The forward phase alone must not already consume W; otherwise the
    // test would not reach the reverse phase.
    CHECK_TRUE(forward_total < w.total);

    // With W-1 the construction fails in the reverse phase and the counts
    // are exactly what the forward phase plus part of the reverse phase
    // spent -- no wrap, no second helping.
    RE2::Options o2 = QuietOptions();
    o2.set_compile_work_limit(w.total - 1);
    RE2 re(pattern, o2);
    CHECK_TRUE(!re.ok());
    CHECK_TRUE(re.error_code() == RE2::ErrorCompileWorkLimit);
    CHECK_TRUE(re.compile_work().phase == kCompilePhaseReverse);
    CHECK_TRUE(re.compile_work().total == w.total - 1);
    CHECK_TRUE(re.compile_work().walk_visits > f.walk_visits + p.walk_visits +
                                                   pre.walk_visits);
    CheckTotalInvariant(re.compile_work());

    delete fp;
    suffix->Decref();
    tree->Decref();
  }
}

// ---------------------------------------------------------------------------
// 4. Edge cases.
// ---------------------------------------------------------------------------

void TestZeroLimitMeansUnlimited() {
  RE2::Options o = QuietOptions();
  o.set_compile_work_limit(0);
  RE2 re("(ab){2,4}", o);
  CHECK_TRUE(re.ok());
  CompileWork w = re.compile_work();
  CHECK_TRUE(w.source_bytes == 0);
  CHECK_TRUE(w.regexp_nodes == 0);
  CHECK_TRUE(w.walk_visits == 0);
  CHECK_TRUE(w.inst_slots == 0);
  CHECK_TRUE(w.total == 0);
  CHECK_TRUE(w.phase == kCompilePhaseNone);
}

void TestTinyLimits() {
  const char* pattern = "a(b|c)";
  CompileWork w = SuccessWork(pattern);
  // Every limit below the successful total fails with the new error code
  // (except 0, which is "unlimited").
  for (uint64_t limit = 1; limit < w.total; limit++) {
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(limit);
    RE2 re(pattern, o);
    CHECK_TRUE(!re.ok());
    CHECK_TRUE(re.error_code() == RE2::ErrorCompileWorkLimit);
    CHECK_TRUE(re.compile_work().total <= limit);
    CheckTotalInvariant(re.compile_work());
  }
  // Source bytes are charged as one all-or-nothing step: a limit below
  // the pattern size cannot even pay for it.
  for (uint64_t limit = 1; limit < strlen(pattern); limit++) {
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(limit);
    RE2 re(pattern, o);
    CHECK_TRUE(!re.ok());
    CHECK_TRUE(re.compile_work().source_bytes == 0);
    CHECK_TRUE(re.compile_work().total == 0);
    CHECK_TRUE(re.compile_work().phase == kCompilePhaseParse);
  }
  {
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(strlen(pattern));
    RE2 re(pattern, o);
    CHECK_TRUE(!re.ok());
    CHECK_TRUE(re.compile_work().source_bytes == strlen(pattern));
    CHECK_TRUE(re.compile_work().total == strlen(pattern));
    CHECK_TRUE(re.compile_work().phase == kCompilePhaseParse);
  }
}

void TestMaxLimit() {
  // The largest representable limit must work and must not overflow.
  RE2::Options o = QuietOptions();
  o.set_compile_work_limit(~0ull);
  RE2 re("(((a|b)c)*d){2,5}", o);
  CHECK_TRUE(re.ok());
  CompileWork w = re.compile_work();
  CheckTotalInvariant(w);
  CHECK_TRUE(w.total > 0);
  CHECK_TRUE(w.total < (1ull << 62));  // sanity: no wraparound near max.
  CHECK_TRUE(w.phase == kCompilePhaseDone);
}

void TestSyntaxErrorsStillReported() {
  struct Case {
    const char* pattern;
    RE2::ErrorCode code;
  } cases[] = {
      {"(", RE2::ErrorMissingParen},
      {"a{3,2}", RE2::ErrorRepeatSize},
      {"\\", RE2::ErrorTrailingBackslash},
      {"[z-a]", RE2::ErrorBadCharRange},
  };
  for (const Case& c : cases) {
    RE2::Options o = QuietOptions();
    o.set_compile_work_limit(~0ull);
    RE2 re(c.pattern, o);
    CHECK_TRUE(!re.ok());
    CHECK_TRUE(re.error_code() == c.code);
    CheckTotalInvariant(re.compile_work());
  }
}

void TestMaxMemStillReported() {
  RE2::Options o = QuietOptions();
  o.set_max_mem(2);
  o.set_compile_work_limit(~0ull);
  RE2 re("[a-z]+", o);
  CHECK_TRUE(!re.ok());
  CHECK_TRUE(re.error_code() == RE2::ErrorPatternTooLarge);

  // And without any compile work limit the behaviour is the same.
  RE2::Options o2 = QuietOptions();
  o2.set_max_mem(2);
  RE2 re2("[a-z]+", o2);
  CHECK_TRUE(!re2.ok());
  CHECK_TRUE(re2.error_code() == RE2::ErrorPatternTooLarge);
}

void TestInterleavedConstruction() {
  // Budgets are per object: a small-limit object in the middle must not
  // affect its neighbours, and vice versa.
  RE2::Options unlimited = QuietOptions();
  unlimited.set_compile_work_limit(~0ull);
  RE2 a("(ab)+", unlimited);
  CHECK_TRUE(a.ok());

  RE2::Options tiny = QuietOptions();
  tiny.set_compile_work_limit(1);
  RE2 b("(ab)+", tiny);
  CHECK_TRUE(!b.ok());

  RE2 c("(ab)+", unlimited);
  CHECK_TRUE(c.ok());
  CHECK_TRUE(a.compile_work().total == c.compile_work().total);
  CHECK_TRUE(a.compile_work().total > 1);
  CHECK_TRUE(b.compile_work().total == 0);
}

void TestNoLeftoverAllocations() {
  // Warm up lazy global state (empty strings/maps) and the DFA machinery.
  {
    RE2 re("(ab)+");
    std::string s;
    CHECK_TRUE(RE2::FullMatch("abab", re, &s));
    CHECK_TRUE(re.ProgramSize() > 0);
    CHECK_TRUE(re.ReverseProgramSize() > 0);
  }

  const char* patterns[] = {
      "(ab){2,4}",
      "(a)(b)|c[0-9]",
      "\\x{263a}+",
      "a(b|c)*d",
      "x{2,5}",
      "x{3,}",
      "(a|b|c|d){4,7}",
      "(",
  };

  // Fail at many limits around the boundary.  Each object is destroyed
  // before the next, so live allocations must return to the baseline.
  for (const char* p : patterns) {
    uint64_t total;
    {
      RE2::Options probe = QuietOptions();
      probe.set_compile_work_limit(~0ull);
      RE2 probe_re(p, probe);
      total = probe_re.compile_work().total;
    }
    if (total == 0)
      total = 64;  // for the syntax-error pattern, try some tiny limits too
    std::vector<uint64_t> limits;
    for (uint64_t l = 1; l <= 12 && l <= total + 12; l++)
      limits.push_back(l);
    if (total > 13) {
      limits.push_back(total - 1);
      limits.push_back(total);
      limits.push_back(total + 1);
    }
    for (uint64_t limit : limits) {
      long long before = LiveAllocations();
      {
        RE2::Options o = QuietOptions();
        o.set_compile_work_limit(limit);
        RE2 re(p, o);
        (void)re.ok();
      }
      long long after = LiveAllocations();
      if (after != before) {
        fprintf(stderr,
                "leak: %lld allocations left after pattern '%s' limit %llu\n",
                after - before, p, (unsigned long long)limit);
        g_failures++;
      }
    }
  }

  // A normal construction after failures must still succeed and match.
  {
    RE2::Options o = QuietOptions();
    RE2 re("a(b|c)*d", o);
    CHECK_TRUE(re.ok());
    std::string cap;
    CHECK_TRUE(RE2::FullMatch("abcbd", re, &cap));
    CHECK_TRUE(cap == "b");
  }
}

// ---------------------------------------------------------------------------
// 6. Shared subtrees (DAGs) are charged once per consumption.
// ---------------------------------------------------------------------------

// Builds the same two-literal concatenation twice: once with two distinct
// literal nodes and once with the same literal node in both slots.  The
// simplify walk charges a visit for processing the second slot in either
// case, so both must cost the same walk work.
void TestSharedSubtreeRevisited() {
  uint64_t walks[2];
  uint64_t nodes[2];
  for (int alias = 0; alias < 2; alias++) {
    Regexp::ParseFlags flags = Regexp::LikePerl;
    Regexp* a = Regexp::NewLiteral('a', flags);
    Regexp* b = Regexp::NewLiteral('a', flags);
    CHECK_TRUE(a != NULL && b != NULL);
    Regexp* subs[2] = {a->Incref(), (alias ? a : b)->Incref()};
    Regexp* concat = Regexp::Concat(subs, 2, flags);
    CHECK_TRUE(concat != NULL);
    a->Decref();
    b->Decref();

    CompileWorkBudget budget(~0ull);
    Regexp* simplified = concat->Simplify(&budget);
    CHECK_TRUE(simplified != NULL);
    CompileWork w = budget.Snapshot();
    nodes[alias] = w.regexp_nodes;
    walks[alias] = w.walk_visits;
    if (simplified != NULL)
      simplified->Decref();
    concat->Decref();
  }
  CHECK_TRUE(walks[0] == walks[1]);
  CHECK_TRUE(nodes[0] == nodes[1]);
}

// ---------------------------------------------------------------------------
// 5. Published-object accessors do not add compile work.
// ---------------------------------------------------------------------------

void TestPublicAccessorsDoNotCharge() {
  RE2::Options o = QuietOptions();
  o.set_compile_work_limit(~0ull);
  RE2 re("(ab){2,4}|x[0-9]+", o);
  CHECK_TRUE(re.ok());
  CompileWork before = re.compile_work();
  for (int i = 0; i < 5; i++) {
    CHECK_TRUE(re.ProgramSize() > 0);
    CHECK_TRUE(re.ReverseProgramSize() > 0);
    std::string s;
    CHECK_TRUE(RE2::PartialMatch("xxababab", re, &s));
    CHECK_TRUE(RE2::FullMatch("ababab", re, &s));
  }
  CompileWork after = re.compile_work();
  CHECK_TRUE(before.source_bytes == after.source_bytes);
  CHECK_TRUE(before.regexp_nodes == after.regexp_nodes);
  CHECK_TRUE(before.walk_visits == after.walk_visits);
  CHECK_TRUE(before.inst_slots == after.inst_slots);
  CHECK_TRUE(before.total == after.total);
}

}  // namespace

int main() {
  TestExactCountsForSimplePatterns();
  TestReplayMatchesEveryCategory();
  TestMatchingSemanticsPreserved();
  TestBoundaries();
  TestStageExhaustion();
  TestNoRecreditAtReverse();
  TestZeroLimitMeansUnlimited();
  TestTinyLimits();
  TestMaxLimit();
  TestSyntaxErrorsStillReported();
  TestMaxMemStillReported();
  TestInterleavedConstruction();
  TestNoLeftoverAllocations();
  TestPublicAccessorsDoNotCharge();
  TestSharedSubtreeRevisited();

  if (g_failures != 0) {
    fprintf(stderr, "COMPILE_WORK_CONTRACT_FAILED failures=%d\n", g_failures);
    return 1;
  }
  printf("COMPILE_WORK_CONTRACT_OK\n");
  return 0;
}
