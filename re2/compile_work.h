// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#ifndef RE2_COMPILE_WORK_H_
#define RE2_COMPILE_WORK_H_

// Deterministic compile-work accounting for RE2 construction.
//
// A CompileWorkBudget is created by a single RE2 constructor (it is never
// shared between RE2 objects, nor stored in globals or thread-local
// storage) and threaded through parsing, simplification and both program
// compilations.  Every charge happens *before* the corresponding work is
// performed.  If the remaining budget is too small, no charge is made, the
// work is not performed, and the budget is marked exhausted.
//
// The numbers are work units, not bytes of memory.

#include <stdint.h>

namespace re2 {

// Stages of construction.  These are also the values reported in
// CompileWork::phase.
enum CompilePhase {
  kCompilePhaseNone = 0,  // no budget was set, or no work has started
  kCompilePhaseParse,     // parsing the pattern (and prefix handling)
  kCompilePhaseSimplify,  // simplifying for the forward program
  kCompilePhaseForward,   // generating the forward program
  kCompilePhaseReverse,   // simplifying/generating the reverse program
  kCompilePhaseDone,      // construction completed successfully
};

// Read-only snapshot of the work charged while constructing an RE2.
struct CompileWork {
  uint64_t source_bytes;  // bytes of the full pattern
  uint64_t regexp_nodes;  // Regexp nodes actually created
  uint64_t walk_visits;   // node entries by the simplify/compile walkers
  uint64_t inst_slots;    // instruction slots allocated by the compiler
  uint64_t total;         // source_bytes + regexp_nodes + walk_visits +
                          // inst_slots
  CompilePhase phase;     // construction stage reached

  CompileWork()
      : source_bytes(0),
        regexp_nodes(0),
        walk_visits(0),
        inst_slots(0),
        total(0),
        phase(kCompilePhaseNone) {}
};

// Mutable ledger used while a single RE2 is being constructed.
// A limit of zero means "unlimited" (the default).
class CompileWorkBudget {
 public:
  explicit CompileWorkBudget(uint64_t limit)
      : limit_(limit),
        remaining_(limit),
        source_bytes_(0),
        regexp_nodes_(0),
        walk_visits_(0),
        inst_slots_(0),
        total_(0),
        phase_(kCompilePhaseNone),
        exhausted_(false) {}

  bool enabled() const { return limit_ != 0; }
  bool exhausted() const { return exhausted_; }

  // Number of units still available (meaningless when disabled).
  uint64_t remaining() const { return remaining_; }

  // Marks the budget as exhausted without charging anything.
  void MarkExhausted() { exhausted_ = true; }

  CompilePhase phase() const { return phase_; }
  void set_phase(CompilePhase phase) {
    if (enabled())
      phase_ = phase;
  }

  // Each of these returns false (without charging anything) if the
  // remaining budget cannot cover the requested work.
  bool ChargeSourceBytes(uint64_t n) { return Charge(n, &source_bytes_); }
  bool ChargeRegexpNode() { return Charge(1, &regexp_nodes_); }
  bool ChargeRegexpNodes(uint64_t n) { return Charge(n, &regexp_nodes_); }
  bool ChargeWalkVisit() { return Charge(1, &walk_visits_); }
  bool ChargeInstSlots(uint64_t n) { return Charge(n, &inst_slots_); }

  CompileWork Snapshot() const {
    CompileWork w;
    w.source_bytes = source_bytes_;
    w.regexp_nodes = regexp_nodes_;
    w.walk_visits = walk_visits_;
    w.inst_slots = inst_slots_;
    w.total = total_;
    w.phase = phase_;
    return w;
  }

 private:
  bool Charge(uint64_t n, uint64_t* counter) {
    if (!enabled())
      return true;
    if (n > remaining_) {
      exhausted_ = true;
      return false;
    }
    remaining_ -= n;
    *counter += n;
    total_ += n;
    return true;
  }

  uint64_t limit_;
  uint64_t remaining_;
  uint64_t source_bytes_;
  uint64_t regexp_nodes_;
  uint64_t walk_visits_;
  uint64_t inst_slots_;
  uint64_t total_;
  CompilePhase phase_;
  bool exhausted_;
};

}  // namespace re2

#endif  // RE2_COMPILE_WORK_H_
