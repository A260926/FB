// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#ifndef RE2_MATCH_SCRATCH_H_
#define RE2_MATCH_SCRATCH_H_

#include <stddef.h>
#include <stdint.h>

#include "re2/pod_array.h"

namespace re2 {

// Thread-local reusable scratch storage for the submatch engines
// (Prog::SearchBitState; the NFA engine reuses its own work object).
//
// A submatch-bearing match call used to allocate several work arrays
// (the BitState visited bitmap, capture registers and job stack; the NFA
// queue arrays, stack and best-match registers) and free them again on
// return.  Under a log gateway's steady traffic each worker thread runs
// the same small set of rules over short lines, so the same arrays are
// requested repeatedly; this pool hands out the retained storage instead,
// making steady-state matching allocation-free.
//
// Retention is strictly bounded.  Every slot has a maximum cached size and
// the whole pool has a byte budget.  A request that exceeds a bound gets
// nullptr back and the caller allocates a transient array (the historical
// per-call allocation, freed at the end of the call).  Thus a temporary
// rule with a very large repetition cannot make a worker thread pin a
// large buffer after the rule (and all RE2 objects) have been destroyed.
class MatchScratch {
 public:
  enum Slot {
    kBitVisited = 0,  // uint64_t visited bitmap
    kBitCap,          // const char* capture registers
    kBitJob,          // BitState::Job stack
    kSlotCount
  };

  // Returns the pool for the calling thread.  Each thread gets its own
  // instance, so matching the same RE2 object from multiple threads needs
  // no synchronization on the scratch.
  static MatchScratch& Thread();

  // Ensures that slot |slot| has at least |bytes| bytes.  On success,
  // returns the storage pointer; when the slot grows, the previous
  // contents are preserved byte-for-byte.  Returns nullptr if |bytes| is
  // larger than the per-slot limit or would exceed the pool budget; the
  // caller must then use transient storage.
  void* Ensure(Slot slot, size_t bytes);

  // Total capacity (in bytes) currently retained by the pool.
  size_t RetainedBytes() const { return retained_bytes_; }

  // Releases all retained storage.  Mainly useful for tests.
  void Reset();

 private:
  struct SlotStorage {
    PODArray<uint8_t> mem;
    size_t capacity = 0;  // bytes currently held in mem
  };

  SlotStorage slots_[kSlotCount];
  size_t retained_bytes_ = 0;
};

}  // namespace re2

#endif  // RE2_MATCH_SCRATCH_H_
