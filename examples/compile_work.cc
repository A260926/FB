// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

// Example for the optional, default-off deterministic compile-work budget.
//
// It shows three things against real RE2 constructions and matches:
//   1. the historical path (no budget, lazy reverse compilation);
//   2. a budgeted construction that succeeds and reports its work counts;
//   3. a tiny budget that deterministically rejects construction with
//      RE2::ErrorCompileWorkLimit and the Parse phase.
//
// The final COMPILE_WORK_DEMO_OK line is printed only after every assertion
// below has passed.  Build/run via task_support/run.sh target.

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>

#include "re2/re2.h"

int main() {
  using re2::RE2;

  const std::string pattern = R"(([A-Za-z]+)-(\d+))";

  // 1. Normal construction: compile-work budget disabled (the default).
  //    Counts stay zero and the reverse program is compiled lazily on first
  //    use, exactly as in upstream RE2.
  RE2::Options normal_options;
  normal_options.set_log_errors(false);
  RE2 normal(pattern, normal_options);
  assert(normal.ok());

  std::string word;
  std::string number;
  assert(RE2::FullMatch("hello-42", normal, &word, &number));
  assert(word == "hello");
  assert(number == "42");
  assert(normal.ProgramSize() > 0);
  assert(normal.ReverseProgramSize() > 0);  // lazily compiled here
  const RE2::CompileWork& normal_work = normal.compile_work();
  assert(normal_work.total == 0);
  assert(normal_work.source_bytes == 0);
  assert(normal_work.regexp_nodes == 0);
  assert(normal_work.walk_visits == 0);
  assert(normal_work.inst_slots == 0);
  std::cout << "normal match: " << word << " / " << number
            << " forward_program=" << normal.ProgramSize()
            << " reverse_program=" << normal.ReverseProgramSize()
            << " compile_work_total=" << normal_work.total << '\n';

  // 2. Budgeted construction with a generous but finite quota.  Budget mode
  //    prepares both directions before the constructor returns, so ok()
  //    reflects the full two-round compilation.
  RE2::Options budgeted_options;
  budgeted_options.set_log_errors(false);
  budgeted_options.set_compile_work_limit(1u << 20);  // 1,048,576 work units
  RE2 budgeted(pattern, budgeted_options);
  assert(budgeted.ok());

  const RE2::CompileWork& work = budgeted.compile_work();
  assert(work.source_bytes == static_cast<uint64_t>(pattern.size()));
  assert(work.regexp_nodes > 0);
  assert(work.walk_visits > 0);
  assert(work.inst_slots > 0);
  assert(work.total == work.source_bytes + work.regexp_nodes +
                         work.walk_visits + work.inst_slots);
  assert(static_cast<int>(work.phase) ==
         static_cast<int>(re2::kCompileWorkPhaseDone));
  assert(budgeted.ReverseProgramSize() > 0);  // already built eagerly

  word.clear();
  number.clear();
  assert(RE2::FullMatch("world-7", budgeted, &word, &number));
  assert(word == "world");
  assert(number == "7");
  // Matching and size accessors do not add compile work to the object.
  assert(budgeted.compile_work().total == work.total);
  std::cout << "budgeted match: " << word << " / " << number
            << " compile_work total=" << work.total
            << " [source_bytes=" << work.source_bytes
            << " regexp_nodes=" << work.regexp_nodes
            << " walk_visits=" << work.walk_visits
            << " inst_slots=" << work.inst_slots << ']' << '\n';

  // 3. Deterministic rejection.  A quota of exactly the pattern byte count
  //    pays the upfront source_bytes charge and leaves nothing for the first
  //    Regexp node creation, so construction fails at the Parse phase with
  //    the new ErrorCompileWorkLimit code.  Completed charges are retained.
  RE2::Options tiny_options;
  tiny_options.set_log_errors(false);
  tiny_options.set_compile_work_limit(static_cast<uint64_t>(pattern.size()));
  RE2 rejected(pattern, tiny_options);
  assert(!rejected.ok());
  assert(rejected.error_code() == RE2::ErrorCompileWorkLimit);
  const RE2::CompileWork& rejected_work = rejected.compile_work();
  assert(static_cast<int>(rejected_work.phase) ==
         static_cast<int>(re2::kCompileWorkPhaseParse));
  assert(rejected_work.source_bytes == static_cast<uint64_t>(pattern.size()));
  assert(rejected_work.regexp_nodes == 0);
  assert(rejected_work.total == static_cast<uint64_t>(pattern.size()));
  std::cout << "deterministic rejection: error_code="
            << static_cast<int>(rejected.error_code())
            << " phase=" << static_cast<int>(rejected_work.phase)
            << " retained_total=" << rejected_work.total << '\n';

  std::cout << "COMPILE_WORK_DEMO_OK\n";
  return 0;
}
