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
