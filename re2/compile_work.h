// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

// Deterministic compile-work budget for RE2 construction.
//
// RE2 already bounds matching complexity (the NFA/DFA engines) and the
// compiled program memory (Options::max_mem).  This header adds a separate,
// per-RE2 accounting of the *compilation work* performed while building one
// RE2 object:
//
//   source_bytes  - the full pattern input byte count, charged first
//   regexp_nodes  - every Regexp node actually created
//   walk_visits   - every node entry by the Simplify and Compiler walkers
//   inst_slots    - every instruction slot allocation by the Compiler
//
// The four counters share one quota (CompileWorkLedger::limit); their sum is
// total.  Charges are made before the counted work runs and a denied charge
// skips that work, so a construction can never spend more than the quota.
// Completed charges are retained on failure and the arithmetic is overflow
// safe: there is no wraparound.
//
// The ledger is owned by a single RE2::Init call and is never shared between
// RE2 objects; there is no global or thread-local ledger.  When
// Options::compile_work_limit() == 0 the feature is disabled: no ledger is
// created and all reported counters stay zero, preserving the historical
// lazy reverse compilation.

#ifndef RE2_COMPILE_WORK_H_
#define RE2_COMPILE_WORK_H_

#include <stdint.h>

namespace re2 {

// Stage of RE2 construction at which a budget exhaustion was observed.
// The order mirrors the pipeline: parsing (including the required-prefix
// extraction that may build the suffix Regexp), the Simplify passes that run
// inside each Compiler round, the forward program compilation and the eager
// reverse program compilation used in budget mode.
enum CompileWorkPhase {
  kCompileWorkPhaseNone = 0,
  kCompileWorkPhaseParse = 1,
  kCompileWorkPhaseSimplify = 2,
  kCompileWorkPhaseForward = 3,
  kCompileWorkPhaseReverse = 4,
  kCompileWorkPhaseDone = 5,
};

// Read-only accounting snapshot returned by RE2::compile_work().
// All counts are work units, not actual memory byte counts.
struct CompileWorkStats {
  uint64_t source_bytes = 0;
  uint64_t regexp_nodes = 0;
  uint64_t walk_visits = 0;
  uint64_t inst_slots = 0;
  uint64_t total = 0;
  CompileWorkPhase phase = kCompileWorkPhaseNone;
};

// Observation seam for tests and embedders that want an independent record
// of the charge sites.  Every callback runs synchronously on the thread
// constructing the RE2 and only for that construction's ledger.  The
// callbacks are notification-only; the ledger's own counters are the
// authoritative accounting.
class CompileWorkObserver {
 public:
  virtual ~CompileWorkObserver() {}

  virtual void OnSourceBytes(uint64_t bytes, CompileWorkPhase phase) {}
  virtual void OnRegexpNode(CompileWorkPhase phase) {}
  virtual void OnWalkVisit(CompileWorkPhase phase) {}
  virtual void OnInstSlots(uint64_t slots, CompileWorkPhase phase) {}

  // Called once, at the first charge that does not fit the remaining quota.
  // 'charged' is the total already accepted and 'request' the denied amount.
  virtual void OnLimitExceeded(CompileWorkPhase phase, uint64_t charged,
                               uint64_t request) {}
};

// Per-construction work ledger.  The class is intentionally small and
// header-only so that it can be threaded through Regexp/Compiler internals
// without touching the build's source list.
class CompileWorkLedger {
 public:
  CompileWorkLedger(uint64_t limit, CompileWorkObserver* observer)
      : limit_(limit),
        source_bytes_(0),
        regexp_nodes_(0),
        walk_visits_(0),
        inst_slots_(0),
        used_(0),
        phase_(kCompileWorkPhaseParse),
        fail_phase_(kCompileWorkPhaseNone),
        observer_(observer) {}

  uint64_t limit() const { return limit_; }

  // True once a charge has been denied.  Sticky for the lifetime of the
  // ledger: the construction aborts and reports ErrorCompileWorkLimit.
  bool exhausted() const { return fail_phase_ != kCompileWorkPhaseNone; }

  CompileWorkPhase fail_phase() const { return fail_phase_; }
  CompileWorkPhase phase() const { return phase_; }

  // Records the stage the pipeline is currently in.  Phase changes after an
  // exhaustion are ignored so the failure phase stays accurate.
  void SetPhase(CompileWorkPhase phase) {
    if (!exhausted())
      phase_ = phase;
  }

  // Marks a fully successful construction.
  void Finish() { phase_ = kCompileWorkPhaseDone; }

  // Charges the full pattern byte count once, before parsing starts.
  bool ChargeSourceBytes(uint64_t bytes) {
    if (!Charge(bytes, &source_bytes_))
      return false;
    if (observer_ != NULL)
      observer_->OnSourceBytes(bytes, phase_);
    return true;
  }

  // Charges one actually created Regexp node, before allocation.
  bool ChargeRegexpNode() {
    if (!Charge(1, &regexp_nodes_))
      return false;
    if (observer_ != NULL)
      observer_->OnRegexpNode(phase_);
    return true;
  }

  // Charges one walker node entry, before PreVisit/the node's work.
  bool ChargeWalkVisit() {
    if (!Charge(1, &walk_visits_))
      return false;
    if (observer_ != NULL)
      observer_->OnWalkVisit(phase_);
    return true;
  }

  // Charges n Compiler instruction slots, before the slots are allocated.
  bool ChargeInstSlots(uint64_t n) {
    if (!Charge(n, &inst_slots_))
      return false;
    if (observer_ != NULL)
      observer_->OnInstSlots(n, phase_);
    return true;
  }

  // Copies the retained counters.  On failure 'phase' is the phase at which
  // the quota was exhausted; on success it is kCompileWorkPhaseDone.
  CompileWorkStats Snapshot() const {
    CompileWorkStats s;
    s.source_bytes = source_bytes_;
    s.regexp_nodes = regexp_nodes_;
    s.walk_visits = walk_visits_;
    s.inst_slots = inst_slots_;
    s.total = used_;
    s.phase = exhausted() ? fail_phase_ : phase_;
    return s;
  }

 private:
  // Accepts n units against counter.  The invariant used_ <= limit_ is
  // maintained, so limit_ - used_ is always well defined and no unsigned
  // wraparound can occur.  A denied charge changes no counter.
  bool Charge(uint64_t n, uint64_t* counter) {
    if (exhausted())
      return false;
    if (n > limit_ - used_) {
      fail_phase_ = phase_;
      if (observer_ != NULL)
        observer_->OnLimitExceeded(fail_phase_, used_, n);
      return false;
    }
    used_ += n;
    *counter += n;
    return true;
  }

  uint64_t limit_;
  uint64_t source_bytes_;
  uint64_t regexp_nodes_;
  uint64_t walk_visits_;
  uint64_t inst_slots_;
  uint64_t used_;  // Sum of the four counters; == CompileWorkStats.total.

  CompileWorkPhase phase_;
  CompileWorkPhase fail_phase_;

  CompileWorkObserver* observer_;  // Non-owning; must outlive construction.

  CompileWorkLedger(const CompileWorkLedger&) = delete;
  CompileWorkLedger& operator=(const CompileWorkLedger&) = delete;
};

}  // namespace re2

#endif  // RE2_COMPILE_WORK_H_
