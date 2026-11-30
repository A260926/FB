/* ----------------------------------------------------------------------------
Copyright (c) 2018-2024, Microsoft Research, Daan Leijen
This is free software; you can redistribute it and/or modify it under the
terms of the MIT license. A copy of the license can be found in the file
"LICENSE" at the root of this distribution.
-----------------------------------------------------------------------------*/

/* ----------------------------------------------------------------------------
  Checked free.

  `mi_free_checked(address)` validates an integer address against a *trusted
  index* that is kept entirely outside the user area (it never points into
  mimalloc pages, the free lists, or user objects). Only the exact user start
  address of a currently live registration is accepted and freed. Interior
  addresses, alignment temporaries, stack addresses, heap handles, unmapped
  addresses and already freed/destroyed addresses are rejected without ever
  reading the candidate's page or block metadata.

  The index is a single open-addressing hash table backed by OS memory (via
  `_mi_os_zalloc`, which does not go through the user allocator and does not
  recurse into it). The table is protected by a leaf spin lock: no allocator
  entry point is ever called while that lock is held, so it cannot form a
  wait cycle with the allocator's own locks.

  This file is compiled separately (it is *not* textually included from
  `src/static.c`). When `MI_CHECKED_FREE` is 0 the only externally visible
  behavior is that `mi_free_checked` returns `MI_CHECKED_DISABLED` for a
  non-zero address; no allocation or free path is modified.
-----------------------------------------------------------------------------*/

#include "mimalloc.h"
#include "mimalloc/internal.h"
#include "mimalloc/atomic.h"

// ------------------------------------------------------------------
// Result enum / public entry (always compiled)
// ------------------------------------------------------------------

mi_decl_nodiscard mi_checked_free_result_t mi_free_checked(uintptr_t address) mi_attr_noexcept
{
  if (address == 0) {
    return MI_CHECKED_NULL;
  }
#if MI_CHECKED_FREE
  // Claim the live exact user start address from the trusted index *before*
  // touching any candidate page/block metadata. If the claim fails this is a
  // rejected candidate and nothing was read or modified.
  if (!_mi_checked_claim(address)) {
    return MI_CHECKED_REJECTED;
  }
  // The address is now known to be a live exact user start address; it is safe
  // to hand to the regular free path. The regular free also unregisters, which
  // is a no-op here since the claim already removed the entry.
  mi_free((void*)address);
  return MI_CHECKED_FREED;
#else
  // Disabled: do not inspect the address, do not free anything.
  return MI_CHECKED_DISABLED;
#endif
}

// ------------------------------------------------------------------
// Trusted index (only when enabled)
// ------------------------------------------------------------------

#if MI_CHECKED_FREE

typedef struct mi_cf_slot_s {
  uintptr_t key;      // user start address, 0 == empty, MI_CF_TOMB == deleted
  uint64_t  heap_id;  // owning heap identity (bookkeeping only; never dereferenced)
} mi_cf_slot_t;

#define MI_CF_TOMB   UINTPTR_MAX
#define MI_CF_MIN_CAP ((size_t)128)

static mi_cf_slot_t*   mi_cf_slots;         // OS-backed slot array (NULL until first use)
static size_t          mi_cf_capacity;      // number of slots (power of two)
static size_t          mi_cf_live;          // number of live registrations
static size_t          mi_cf_tomb;          // number of tombstones
static mi_memid_t      mi_cf_memid;         // provenance of the slot array
static size_t          mi_cf_bytes;         // requested size of the slot array
static _Atomic(uintptr_t) mi_cf_lockword = 0;
static _Atomic(size_t)    mi_cf_seam_fail = 0;   // test seam: fail next N registrations

static inline void mi_cf_lock(void) {
  uintptr_t expected = 0;
  while (!mi_atomic_cas_strong_acq_rel(&mi_cf_lockword, &expected, (uintptr_t)1)) {
    mi_atomic_yield();
    expected = 0;
  }
}

static inline void mi_cf_unlock(void) {
  mi_atomic_store_release(&mi_cf_lockword, (uintptr_t)0);
}

static inline uint64_t mi_cf_hash(uintptr_t key) {
  uint64_t x = (uint64_t)key;
  x += 0x9E3779B97F4A7C15ULL;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
  return x ^ (x >> 31);
}

// Is there room for one more insertion in a table of `cap` slots?
static inline bool mi_cf_fits(size_t cap, size_t live, size_t tomb) {
  return (cap != 0 && (live + tomb + 1) * 4 < cap * 3);
}

// Desired capacity for the next insertion: 0 means "current table is fine".
// May return the current capacity to request an in-place compaction (which
// drops tombstones and thus reuses the same management space), or double it
// when more than half the slots are live.
static size_t mi_cf_desired_cap(size_t cap, size_t live, size_t tomb) {
  if (cap == 0) return MI_CF_MIN_CAP;
  if (mi_cf_fits(cap, live, tomb)) return 0;
  if ((live + 1) * 4 > cap * 2) return cap * 2;
  return cap;   // compact at the same capacity
}

// Allocate a fresh slot array of `cap` entries (OS memory, zero initialized).
static bool mi_cf_alloc_slots(size_t cap, mi_cf_slot_t** pslots, mi_memid_t* pmemid, size_t* pbytes) {
  const size_t bytes = cap * sizeof(mi_cf_slot_t);
  mi_memid_t memid;
  mi_cf_slot_t* slots = (mi_cf_slot_t*)_mi_os_zalloc(bytes, &memid);
  if (slots == NULL) return false;
  *pslots = slots;
  *pmemid = memid;
  *pbytes = bytes;
  return true;
}

static void mi_cf_free_slots(mi_cf_slot_t* slots, mi_memid_t memid, size_t bytes) {
  if (slots != NULL) {
    _mi_os_free(slots, bytes, memid);
  }
}

// Insert all live entries of `src` into `dst` (which must be zeroed).
static void mi_cf_rehash_into(mi_cf_slot_t* dst, size_t cap, const mi_cf_slot_t* src, size_t oldcap) {
  const size_t mask = cap - 1;
  for (size_t i = 0; i < oldcap; i++) {
    const uintptr_t key = src[i].key;
    if (key == 0 || key == MI_CF_TOMB) continue;
    size_t idx = (size_t)(mi_cf_hash(key) & mask);
    while (dst[idx].key != 0) {
      idx = (idx + 1) & mask;
    }
    dst[idx].key = key;
    dst[idx].heap_id = src[i].heap_id;
  }
}

// Insert (or idempotently confirm) a live registration without allocating.
// Caller holds the lock and has ensured there is room. Returns false if the
// probe sequence is full (caller must make room and retry).
static bool mi_cf_insert_noalloc(uintptr_t key, uint64_t heap_id) {
  const size_t mask = mi_cf_capacity - 1;
  size_t idx = (size_t)(mi_cf_hash(key) & mask);
  size_t first_tomb = SIZE_MAX;
  for (size_t n = 0; n < mi_cf_capacity; n++) {
    const uintptr_t k = mi_cf_slots[idx].key;
    if (k == key) {
      // already registered (idempotent; nested public wrappers may republish)
      mi_cf_slots[idx].heap_id = heap_id;
      return true;
    }
    if (k == 0) {
      size_t const use = (first_tomb != SIZE_MAX ? first_tomb : idx);
      mi_cf_slots[use].key = key;
      mi_cf_slots[use].heap_id = heap_id;
      mi_cf_live++;
      if (first_tomb != SIZE_MAX) mi_cf_tomb--;
      return true;
    }
    if (k == MI_CF_TOMB && first_tomb == SIZE_MAX) {
      first_tomb = idx;
    }
    idx = (idx + 1) & mask;
  }
  if (first_tomb != SIZE_MAX) {
    mi_cf_slots[first_tomb].key = key;
    mi_cf_slots[first_tomb].heap_id = heap_id;
    mi_cf_live++;
    mi_cf_tomb--;
    return true;
  }
  return false;
}

// Install a freshly prepared, zeroed slot array, migrating all live entries of
// the old table into it. Caller holds the lock. The old OS-backed array is
// released *after* the lock is dropped (see `_mi_checked_register`).
static void mi_cf_install(mi_cf_slot_t* slots, size_t cap, mi_memid_t memid, size_t bytes,
                          mi_cf_slot_t** pold, mi_memid_t* poldmemid, size_t* poldbytes) {
  if (mi_cf_slots != NULL) {
    mi_cf_rehash_into(slots, cap, mi_cf_slots, mi_cf_capacity);
  }
  *pold = mi_cf_slots;
  *poldmemid = mi_cf_memid;
  *poldbytes = mi_cf_bytes;
  mi_cf_slots = slots;
  mi_cf_capacity = cap;
  mi_cf_memid = memid;
  mi_cf_bytes = bytes;
  mi_cf_tomb = 0;
}

// Remove a live registration. Caller holds the lock. Returns true if it was live.
static bool mi_cf_take_locked(uintptr_t key) {
  if (mi_cf_slots == NULL) return false;
  if (key == 0 || key == MI_CF_TOMB) return false;   // 0/tomb are sentinels, never live user start addresses
  const size_t mask = mi_cf_capacity - 1;
  size_t idx = (size_t)(mi_cf_hash(key) & mask);
  for (size_t n = 0; n < mi_cf_capacity; n++) {
    const uintptr_t k = mi_cf_slots[idx].key;
    if (k == 0) return false;
    if (k == key) {
      mi_cf_slots[idx].key = MI_CF_TOMB;
      mi_cf_live--;
      mi_cf_tomb++;
      return true;
    }
    idx = (idx + 1) & mask;
  }
  return false;
}

// ------------------------------------------------------------------
// Internal hooks used by the allocator
// ------------------------------------------------------------------

bool _mi_checked_register(void* p, mi_heap_t* heap) mi_attr_noexcept
{
  if (p == NULL) return true;
  const uintptr_t key = (uintptr_t)p;
  const uint64_t heap_id = (heap != NULL ? heap->checked_heap_id : 0);

  for (;;) {
    // Decide (under the lock) how much metadata, if any, this insertion needs.
    mi_cf_lock();
    // Test seam: fail registration metadata preparation without faking a block
    // allocation failure. The caller then recovers the un-published object.
    size_t seam = mi_atomic_load_relaxed(&mi_cf_seam_fail);
    if (seam > 0) {
      mi_atomic_store_relaxed(&mi_cf_seam_fail, seam - 1);
      mi_cf_unlock();
      return false;
    }
    const size_t want = mi_cf_desired_cap(mi_cf_capacity, mi_cf_live, mi_cf_tomb);
    if (want == 0) {
      const bool ok = mi_cf_insert_noalloc(key, heap_id);
      mi_cf_unlock();
      if (ok) return true;
      continue;  // lost a race for room; retry
    }
    mi_cf_unlock();

    // Prepare fresh metadata *outside* the lock: `_mi_os_zalloc` may touch the
    // arena/subprocess allocator and must never be called while our lock is held.
    mi_cf_slot_t* slots; mi_memid_t memid; size_t bytes;
    if (!mi_cf_alloc_slots(want, &slots, &memid, &bytes)) {
      // Prefer inserting into the current table if it still has any empty slot.
      mi_cf_lock();
      const bool ok = (mi_cf_capacity != 0 && mi_cf_insert_noalloc(key, heap_id));
      mi_cf_unlock();
      return ok;
    }

    // Install under the lock (this keeps a concurrent grow/compact consistent).
    mi_cf_slot_t* old = NULL; mi_memid_t oldmemid = _mi_memid_none(); size_t oldbytes = 0;
    mi_cf_lock();
    const size_t want2 = mi_cf_desired_cap(mi_cf_capacity, mi_cf_live, mi_cf_tomb);
    if (want2 == 0) {
      // room appeared meanwhile: use the current table, discard our buffer
      const bool ok = mi_cf_insert_noalloc(key, heap_id);
      mi_cf_unlock();
      mi_cf_free_slots(slots, memid, bytes);
      return ok;
    }
    if (want2 != want) {
      // the table changed size under us; our buffer is the wrong size
      mi_cf_unlock();
      mi_cf_free_slots(slots, memid, bytes);
      continue;
    }
    mi_cf_install(slots, want, memid, bytes, &old, &oldmemid, &oldbytes);
    const bool ok = mi_cf_insert_noalloc(key, heap_id);
    mi_cf_unlock();
    mi_cf_free_slots(old, oldmemid, oldbytes);
    return ok;
  }
}

void _mi_checked_unregister(void* p) mi_attr_noexcept
{
  if (p == NULL) return;
  mi_cf_lock();
  (void)mi_cf_take_locked((uintptr_t)p);
  mi_cf_unlock();
}

bool _mi_checked_claim(uintptr_t address) mi_attr_noexcept
{
  mi_cf_lock();
  const bool ok = mi_cf_take_locked(address);
  mi_cf_unlock();
  return ok;
}

void _mi_checked_forget_heap(uint64_t heap_id) mi_attr_noexcept
{
  mi_cf_lock();
  if (mi_cf_slots != NULL) {
    for (size_t i = 0; i < mi_cf_capacity; i++) {
      const uintptr_t k = mi_cf_slots[i].key;
      if (k == 0 || k == MI_CF_TOMB) continue;
      if (mi_cf_slots[i].heap_id == heap_id) {
        mi_cf_slots[i].key = MI_CF_TOMB;
        mi_cf_live--;
        mi_cf_tomb++;
      }
    }
  }
  mi_cf_unlock();
}

// ------------------------------------------------------------------
// Test / observation seams
// ------------------------------------------------------------------

void mi_checked_free_fail_next(size_t count) mi_attr_noexcept
{
  mi_atomic_store_release(&mi_cf_seam_fail, count);
}

size_t mi_checked_free_live_count(void) mi_attr_noexcept
{
  mi_cf_lock();
  const size_t n = mi_cf_live;
  mi_cf_unlock();
  return n;
}

size_t mi_checked_free_metadata_capacity(void) mi_attr_noexcept
{
  mi_cf_lock();
  const size_t n = mi_cf_capacity;
  mi_cf_unlock();
  return n;
}

#else  // !MI_CHECKED_FREE

// Disabled build: observation seams are inert and never touch any state.
void mi_checked_free_fail_next(size_t count) mi_attr_noexcept { MI_UNUSED(count); }
size_t mi_checked_free_live_count(void) mi_attr_noexcept { return 0; }
size_t mi_checked_free_metadata_capacity(void) mi_attr_noexcept { return 0; }

#endif // MI_CHECKED_FREE
