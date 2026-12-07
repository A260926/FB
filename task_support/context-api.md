Public declarations to add to the production headers:

```c
/* quickjs.h */
void JS_CloseContextJobs(JSContext *ctx);
bool JS_IsContextJobsClosed(JSContext *ctx);

/* quickjs-libc.h */
void js_std_close_context(JSContext *ctx);
int js_std_loop_once_ctx(JSContext *pump, JSContext **error_ctx);
```

The query starts false for every new context. Closing a job lane is permanent
for that context, discards all pending entries whose JSJobEntry context is it,
and does not execute any of them. JS_EnqueueJob on a closed lane succeeds as a
no-op without consuming borrowed arguments. The libc close operation additionally
retires that context's timer callbacks, sleepAsync completions, and rejection
tracker records. It may be called reentrantly from a currently running callback;
it must neither free the running context nor release a currently borrowed value.
The host keeps contexts alive until all synchronous calls using them return.

The error output argument may be NULL. Otherwise every call clears it initially,
and only -2 assigns the context that owns the failing job or timer. The engine's
original exception remains available via JS_GetException on that context.
The return convention is the upstream one: -2 error, -1 idle, 0 continue, positive
milliseconds until the next timer. No time virtualization is introduced.

Closing a context does not close a JSRuntime. It does not release host references
or force JS objects retained elsewhere to finalize. The host must balance its own
JSValue ownership and then use the normal JS_FreeContext/JS_RunGC/JS_FreeRuntime
sequence. These APIs cover one thread and do not add worker or I/O-handler close.

## Embedding guide: close timing and reference responsibility

The intended desktop-app shape is one `JSRuntime` shared by several preview
`JSContext`s (one per preview), each with its own `qjs:os` module instance,
timer ids and Promise activity. The pump may be driven from any one of the
contexts (the "pump context"); every job and timer is attributed to the
context that registered it, so pumping with context B never attributes A's
failures or lifetimes to B.

### When to call the close entry

- Call `js_std_close_context(ctx)` from the UI close action, or from host
  code between pump iterations. It is also safe to call it **reentrantly**
  from a running JavaScript or C callback of the same context or of a sibling
  context (for example a "close preview" host function invoked by a timer
  callback). The call is permanent and idempotent: repeated calls, calls
  after the lane was already closed with `JS_CloseContextJobs`, and calls
  from inside the callback being retired are all safe.
- The call first flips the context's job lane to closed, so no new
  executable job can be produced, and only then removes the context's
  queued engine jobs, `setTimeout`/`setInterval` entries, `sleepAsync`
  completion waiters and pending rejection-tracker records. Cleanup runs
  do not execute the discarded entries and never run a "drain first" pass.
- A callback that has already started (the current job or the currently
  firing timer) is allowed to finish and return normally. Its callback value
  is held by a temporary reference for the duration of the call, so closing
  its own timer reentrantly cannot free the function out from under the
  running frame. Callbacks that have not started never run.
- After close, `JS_EnqueueJob(ctx, ...)` returns `0` as a no-op (no entry,
  no exception, the caller's `argv` values stay borrowed and owned by the
  caller), and `setTimeout`/`setInterval`/`sleepAsync` on that context throw
  a `TypeError` without allocating a timer. `clearTimeout`/`clearInterval`
  remain callable (the id space is shared per runtime).
- Cancelling a `sleepAsync` wait only removes its completion action: the
  Promise returned to the embedder stays `pending`; the engine never invokes
  its reject callbacks on close. If the host still holds the Promise
  `JSValue`, it remains valid until the host frees it or the context is torn
  down.

### Lifetime guarantees the host must honor

- `js_std_close_context` and `JS_CloseContextJobs` do **not** call
  `JS_FreeContext`, do not free the `JSContext`, and do not end the
  `JSRuntime`. Sibling previews keep running.
- The host must keep the closed `JSContext` pointer valid until the current
  synchronous call stack and the pump call that drove it have returned.
  Do not call `JS_FreeContext` from inside a callback or while a pump
  iteration is on the stack; close only retires asynchronous entries.
- The engine releases only the references it itself duplicated when the
  entries were registered (job `argv`, timer callback functions, tracker
  promise/reason values). It does **not** release `JSValue`s owned by the
  embedder, values stored in the context globals, or objects retained by
  JavaScript; those are reclaimed by the normal reference counting and GC.
  In particular, a native object with a finalizer that was only reachable
  from the closed queue/timer is finalized as soon as the close releases
  that internal reference (possibly synchronously); an object still rooted
  by a global or by a host `JSValue` survives until the host drops it and
  the `JS_FreeContext` / `JS_RunGC` / `JS_FreeRuntime` sequence runs.
- There is no global table that pins closed contexts alive; the
  timer/rejection lists store a borrowed context pointer and every entry
  belonging to the closed context is removed by the close call. The
  converse ownership rule is therefore that the host tears contexts down
  with `JS_FreeContext` (and a `JS_RunGC`) only after all pump calls and
  callbacks that reference them have returned.

### Recommended teardown sequence

For a single preview while the application and other previews stay alive:

1. `js_std_close_context(ctx)` at close time. Continue pumping the surviving
   contexts with `js_std_loop_once_ctx(survivor, &err_ctx)`; the closed
   context contributes no further work and its entries are gone.
2. Keep using the runtime and the other contexts normally.
3. When the whole runtime is shut down, release the host's own `JSValue`
   references, call `js_std_free_handlers(rt)` once (it owns the shared
   timer / rejection / I/O lists for the whole runtime — do not call it to
   close one preview), then `JS_FreeContext` for each context,
   `JS_RunGC(rt)` and `JS_FreeRuntime(rt)` — the same order as
   `demo/existing.c`.

### Error attribution

`js_std_loop_once_ctx(pump, &error_ctx)` keeps the upstream return
convention (`-2` error, `-1` idle, `0` more work, positive milliseconds to
the next timer) and clears `*error_ctx` on every call when the pointer is
non-NULL. On `-2`, `*error_ctx` is the context that owns the failing job
(entry context from `JS_EnqueueJob`) or the failing timer (registration
context stored on the timer), which may differ from `pump`. The original
exception object is still in the runtime exception slot and is retrieved
with `JS_GetException(error_ctx)`; the host then owns the returned value and
must `JS_FreeValue` it. Pass `NULL` for `error_ctx` when attribution is not
needed; `js_std_loop_once` is exactly that wrapper. `js_std_loop` uses the
same ownership rules for jobs and timers and formats unhandled-rejection
reports with each record's owning context.

### Scope

This covers one thread and the engine job queue plus the `qjs:os` timer and
Promise-rejection tracking interfaces. It does not close file-descriptor
handlers, signal handlers or Worker ports, and it introduces no time
virtualization or cross-thread synchronization.

