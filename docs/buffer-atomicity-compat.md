# Failure atomicity of `evbuffer_add_buffer_reference()` and `evbuffer_remove_buffer()`

This note describes a behavior clarification made to two evbuffer
entry points.  It is relevant if your code calls either function and
does not already handle a `-1` return, or if it depended on
side-effects observable after a failed call.

## What did not change

* **API and ABI.**  No function signatures, structures, or public
  constants were added, removed, or altered.
* **Success-path semantics.**
  * `evbuffer_add_buffer_reference(dst, src)` still appends a
    non-destructive snapshot of `src` to `dst`: one shared
    (multicast) chain per source chain, pointing at the *same* data
    storage.  Source chains become immutable, the source buffer's
    reference count is increased per shared chain, and all of that is
    released exactly once when the last referencing chain is freed.
  * `evbuffer_remove_buffer(src, dst, n)` still moves
    `min(n, evbuffer_get_length(src))` bytes and returns that count.
    Whole chains are still *moved* (never copied byte-by-byte); only
    the tail fragment that crosses a chain boundary is copied.
  * Zero-length operations, self-operations, frozen front/back ends,
    and unsupported chain types (multicast or file-segment sources)
    keep their existing outcomes (`0` no-op or `-1` rejection).
* **Locking.**  The functions keep their existing locking behavior.

## What changed

Both entry points are now **atomic on failure**.  When either returns
`-1` — because an allocation failed (out of memory) or because an
existing rejection condition applied — then:

* the contents and lengths of both buffers are exactly as before the
  call;
* no chain references were created, moved, or destroyed, and no chain
  became (or stopped being) immutable;
* no cleanup callbacks for referenced memory were invoked or lost;
* no change-callback accounting was touched: `n_added`/`n_deleted`
  seen by evbuffer callbacks are unaffected, and any previously queued
  deferred notification is preserved (neither extended nor dropped).

In other words, a `-1` return is always a clean no-op, and it is safe
to retry the operation later.

### `evbuffer_add_buffer_reference()`

Previously, if an allocation failed partway through, the function
could append only the first few reference chains, still return `0`,
and record the *entire* source length in the destination's change
callbacks.  It now prepares every new reference chain first and
commits them only when all allocations have succeeded; on failure it
returns `-1` and changes nothing.  As before, only whole source
chains are shared — no temporary contiguous copy of the source is
ever made.

### `evbuffer_remove_buffer()`

Previously, after the whole-chain portion had been moved, a failed
allocation for the remaining tail fragment was silently ignored: the
bytes were removed from the source but never appeared in the
destination, and the function still reported success.  The tail copy
is now prepared before anything is moved, and the move is committed
only when the copy exists.  The whole-buffer shortcut
(`datlen >= evbuffer_get_length(src)`) now also propagates a failure
from the underlying `evbuffer_add_buffer()` instead of ignoring it.

One observable detail on the success path: the copied tail fragment is
now always its own destination chain, allocated up front.  Previously
it could be merged into the destination's mutable last chain when
space remained.  Visible bytes, lengths, and callback accounting are
identical; only the chain layout observed through `evbuffer_peek()`
may differ in that corner.

## What callers should do

* Keep checking the return value.  On `-1`, both buffers are
  untouched, so the operation can simply be retried when the condition
  (for example, memory pressure) has passed.  See
  `sample/buffer-shared-retry.c` for a complete example.
* Do not depend on partial results from a failed call; none exist
  anymore (previously a failed `evbuffer_add_buffer_reference()` could
  leave a partial snapshot behind).
* Callers that previously "worked around" the swallowed
  `evbuffer_remove_buffer()` tail-copy failure by draining the source
  themselves should remove that workaround: no bytes are lost from
  either buffer on failure now.

## Regression coverage

* `test/buffer_atomic_contract.c` — deterministic contract tests
  (groups: reference, transfer, callbacks, model) driven by
  `task_support/run.sh target` under ASan/UBSan.  Every allocation
  point of both operations is failed individually from a fresh state,
  and the model group cross-checks a chain-exact independent model
  over 128 fixed seeds.
* `test/buffer_atomic_fuzz.c` — `LLVMFuzzerTestOneInput` entry point
  sharing the same bounded model core for coverage-guided fuzzing.
