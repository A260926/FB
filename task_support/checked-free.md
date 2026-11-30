# Checked free (`mi_free_checked`)

`mi_free_checked(uintptr_t address)` is a checked-free entry point for local
memory-error regression tests. It safely rejects an illegal free instead of
corrupting the allocator.

## Build switch

`MI_CHECKED_FREE` defaults to `0`.

* **Disabled (`0`)**: a non-zero address returns `MI_CHECKED_DISABLED` and a
  zero address returns `MI_CHECKED_NULL`. The address is never inspected and
  nothing is freed; the regular allocator is unchanged. All allocation and free
  paths behave exactly as before.
* **Enabled (`1`)**: see the semantics below. The new module is
  `src/checked-free.c`, compiled and linked separately (it is *not* textually
  included from `src/static.c`).

The public enum and declaration live in `include/mimalloc.h`:

```c
typedef enum {
  MI_CHECKED_FREED,     // exact live user start address claimed and freed
  MI_CHECKED_NULL,      // address was zero
  MI_CHECKED_REJECTED,  // not a live exact user start address; nothing changed
  MI_CHECKED_DISABLED   // built with MI_CHECKED_FREE=0; nothing inspected/freed
} mi_checked_free_result_t;
mi_checked_free_result_t mi_free_checked(uintptr_t address);
```

## Semantics (enabled)

* Only the **exact user start address** of a **currently live** registration is
  accepted (returns `MI_CHECKED_FREED`) and freed.
* `0` returns `MI_CHECKED_NULL`.
* Everything else returns `MI_CHECKED_REJECTED`: interior addresses of a live
  object, alignment slack / temporary over-allocation bases, stack addresses,
  heap handles, already freed objects, destroyed-heap addresses, and unmapped
  addresses. A rejected live object is left fully usable.
* The address is used only as an integer to query a trusted index. Before the
  live registration is confirmed *and claimed*, no function that reads the
  candidate's page, block header, padding, or free list is called.
* The index lives outside the user objects and the free-list metadata, and is
  managed with OS/allocator-internal facilities only (no `mi_malloc` family,
  no libc `malloc`).

### What gets registered

Successful non-`NULL` returns (including zero-sized objects) from:

`mi_malloc`, `mi_malloc_small`, `mi_zalloc`, `mi_zalloc_small`, `mi_calloc`,
`mi_mallocn`; the `mi_heap_*` variants; plain and heap `malloc/zalloc/calloc`
aligned and aligned-at; `mi_expand` (keeps the existing single registration);
`realloc` / `rezalloc` and their heap/aligned/_at variants; and
`mi_reallocf`. `mi_good_size`-style helpers are unaffected.

* Registration is keyed on the **final returned user pointer**. A temporary
  over-allocated base or other address inside the alignment slack is never
  published as a freeable object. `heap` management objects and the index
  itself are not user objects.
* The same object is never registered twice.
* Out-of-scope (not supported, and the runner keeps them off): `MI_GUARDED`,
  libc malloc override, external arenas, and unload/reload.

### Retirement

Every path that ends a user object's lifetime ends the same registration:
`mi_free`, `mi_free_size`, `mi_free_size_aligned`, `mi_free_aligned`,
`mi_free_checked` (the claim removes the entry), and the internal frees done by
realloc moves. For in-place realloc the single registration is preserved.

### realloc

* In-place success keeps exactly one live registration.
* Moving success ends the old pointer and publishes the final new pointer.
* Failure keeps the old object's contents and registration.
* If the new registration metadata cannot be prepared, the new object is
  recovered and `NULL` is returned; a moving realloc never frees the old object
  before it knows the new registration can be prepared.

## Concurrency

* For two threads racing `mi_free_checked` on the same address, **at most one**
  call returns `MI_CHECKED_FREED`; the other returns `MI_CHECKED_REJECTED`. The
  claim is a single atomic "remove" under the index lock, so a caller cannot
  "see it live", unlock, and then decide separately.
* Normal allocation/free of *different* live objects proceeds concurrently. The
  index uses a leaf spin lock; the allocator is never entered while that lock is
  held, so it cannot form a wait cycle with the allocator's own locks. The index
  is not lock-free, which is allowed.
* Use is safe from a thread other than the allocating thread once the owner has
  exited (for example after `join`).

## Heap lifecycle

* `mi_heap_delete` (and owner-thread exit) abandon pages but leave still-live
  objects registered: they remain freeable from another thread.
* `mi_heap_destroy` (at the allowed synchronization point, with no concurrent
  allocation/free/checked-free on that heap) ends every registration of that
  heap *before* the pages are released; afterwards the old integer addresses
  return `MI_CHECKED_REJECTED` without reading a revoked mapping. Registrations
  never borrow a destroyed heap or `theap`; the index stores only a numeric heap
  identity, never a `mi_heap_t*`.
* The index serves only current live registrations plus bounded management
  space. Repeated allocate/free, and repeated heap create/destroy, reuse the
  metadata high-water mark instead of accumulating history. No user pages are
  retained for lookup.

## Address reuse (no stale detection)

If the same address is later handed out again for a new object, a stale integer
address cannot be distinguished; `mi_free_checked` then operates on the
*current* object. Recognizing stale references across address reuse is **not**
promised. Tests that race a duplicate free must not let that address be
reallocated until both attempts complete.

## Directed failure seam (tests / opt-in builds)

`MI_CHECKED_FREE=1` builds expose:

```c
void   mi_checked_free_fail_next(size_t count);  // fail the next `count` registrations
size_t mi_checked_free_live_count(void);         // current live registrations
size_t mi_checked_free_metadata_capacity(void);  // current index slot capacity
```

`mi_checked_free_fail_next` makes only the *registration metadata preparation*
fail for the next `count` new objects (as if the index were out of memory). It
never fakes a user block allocation failure: the allocator still obtains the
block, then recovers it and returns `NULL` (for a moving realloc the old object
is kept). In the default `MI_CHECKED_FREE=0` build these are inert. The live
count and capacity helpers let tests verify that management space is reused
across create/destroy churn without inferring it from RSS or wall time.

## Tests

`test/checked_free_cases.c` registers `addresses`, `lifecycle`, and `threads`
cases via `task_support/check.h`; it does not define `main`. Illegal candidates
are only passed as integers to `mi_free_checked` (never actually read/written),
and rejected live objects are content-checked and then freed normally.
`examples/checked_free.c` shows one rejection and one successful free and prints
`CHECKED_FREE_EXAMPLE_OK`.
