// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.
//
// Demonstrates RE2's deterministic compile-work budget.
//
// An untrusted regular expression is compiled with a work limit chosen by
// the caller.  Construction either succeeds (and then matches normally) or
// fails deterministically with ErrorCompileWorkLimit, without ever doing more
// than the allotted work.  The budget covers parsing, simplification and both
// the forward and reverse program compilations.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include "re2/re2.h"

namespace {

void PrintWork(const char* label, const re2::RE2& re) {
  re2::CompileWork w = re.compile_work();
  printf("%s: total=%llu (source_bytes=%llu regexp_nodes=%llu "
         "walk_visits=%llu inst_slots=%llu) phase=%d\n",
         label, static_cast<unsigned long long>(w.total),
         static_cast<unsigned long long>(w.source_bytes),
         static_cast<unsigned long long>(w.regexp_nodes),
         static_cast<unsigned long long>(w.walk_visits),
         static_cast<unsigned long long>(w.inst_slots),
         static_cast<int>(w.phase));
}

bool Run() {
  // The expression is assumed to come from an untrusted caller.
  const char* kUntrustedPattern = "((ab){2,4}|[0-9]+)-(\\x{263a}+)";

  // First, find out how much work a successful compile actually costs.
  // In a real service this number would be measured once for a given
  // pattern (or chosen from an operator-configured cap).
  uint64_t needed;
  {
    re2::RE2::Options options;
    options.set_log_errors(false);
    options.set_compile_work_limit(~0ull);  // unlimited for measurement
    re2::RE2 probe(kUntrustedPattern, options);
    if (!probe.ok()) {
      fprintf(stderr, "probe compile failed: %s\n", probe.error().c_str());
      return false;
    }
    needed = probe.compile_work().total;
    if (needed == 0) {
      fprintf(stderr, "unexpected zero work for probe compile\n");
      return false;
    }
    PrintWork("probe", probe);
  }

  // Normal case: a budget that is exactly enough.  The object is valid and
  // matching behaves exactly as without a budget (captures included).
  {
    re2::RE2::Options options;
    options.set_log_errors(false);
    options.set_compile_work_limit(needed);
    re2::RE2 re(kUntrustedPattern, options);
    if (!re.ok()) {
      fprintf(stderr, "compile with exact budget failed: %s\n",
              re.error().c_str());
      return false;
    }
    if (re.compile_work().total != needed) {
      fprintf(stderr, "exact-budget total mismatch\n");
      return false;
    }
    PrintWork("exact", re);

    std::string whole, repeated, smileys;
    if (!re2::RE2::FullMatch("ababab-\xe2\x98\xba\xe2\x98\xba", re, &whole,
                             &repeated, &smileys)) {
      fprintf(stderr, "expected match failed\n");
      return false;
    }
    if (whole != "ababab" || repeated != "ab" ||
        smileys != "\xe2\x98\xba\xe2\x98\xba") {
      fprintf(stderr, "unexpected captures\n");
      return false;
    }
    if (!re2::RE2::FullMatch("12345-\xe2\x98\xba", re, &whole, &repeated,
                             &smileys)) {
      fprintf(stderr, "expected digit match failed\n");
      return false;
    }
    if (whole != "12345" || repeated != "" || smileys != "\xe2\x98\xba") {
      fprintf(stderr, "unexpected digit captures\n");
      return false;
    }
    if (re2::RE2::FullMatch("ab-\xe2\x98\xba", re)) {
      fprintf(stderr, "expected non-match\n");
      return false;
    }
  }

  // Deterministic refusal: one unit short.  This must fail in the reverse
  // phase, having spent exactly the budget, and report the new error code.
  {
    re2::RE2::Options options;
    options.set_log_errors(false);
    options.set_compile_work_limit(needed - 1);
    re2::RE2 re(kUntrustedPattern, options);
    if (re.ok()) {
      fprintf(stderr, "compile one unit short unexpectedly succeeded\n");
      return false;
    }
    if (re.error_code() != re2::RE2::ErrorCompileWorkLimit) {
      fprintf(stderr, "wrong error code %d\n", re.error_code());
      return false;
    }
    if (re.compile_work().total != needed - 1) {
      fprintf(stderr, "refused compile did not spend exactly the budget\n");
      return false;
    }
    if (re.compile_work().phase != re2::kCompilePhaseReverse) {
      fprintf(stderr, "expected reverse-phase refusal, got phase %d\n",
              static_cast<int>(re.compile_work().phase));
      return false;
    }
    if (re.ProgramSize() != -1 || re.ReverseProgramSize() != -1) {
      fprintf(stderr, "refused object reported a program size\n");
      return false;
    }
    PrintWork("refused", re);
  }

  // A hard ceiling for an unknown pattern: compile with a small budget and
  // reject whatever does not fit.  This never runs the unbounded path.
  {
    const uint64_t kCeiling = 64;
    re2::RE2::Options options;
    options.set_log_errors(false);
    options.set_compile_work_limit(kCeiling);
    re2::RE2 re(kUntrustedPattern, options);
    if (re.ok()) {
      fprintf(stderr, "small-ceiling compile unexpectedly succeeded\n");
      return false;
    }
    if (re.error_code() != re2::RE2::ErrorCompileWorkLimit) {
      fprintf(stderr, "small-ceiling wrong error code %d\n", re.error_code());
      return false;
    }
    if (re.compile_work().total > kCeiling) {
      fprintf(stderr, "small-ceiling budget overspent\n");
      return false;
    }
    PrintWork("ceiling", re);
  }

  return true;
}

}  // namespace

int main() {
  if (!Run())
    return 1;
  printf("COMPILE_WORK_DEMO_OK\n");
  return 0;
}
