Fix Namespace.bindEmitter in vendor/cls/context.cjs, with the lower-level registration facility in vendor/emitter-listener/listener.cjs. Keep the public cls API and native async_hooks. Do not replace EventEmitter or AsyncLocalStorage/CLS wholesale. The original helper export wrapEmitter(emitter,onAddListener,onEmit) remains available and keeps its legacy simple use behavior.

Add wrapEmitter.registerHooks(emitter,key,{capture,invoke}), returning emitter. key is an object; repeated registration of the same emitter/key is idempotent (first hooks remain). Namespace.bindEmitter must delegate to this facility with its namespace identity. For each future native listener registration, capture(listener,eventName) is called once for each hook key already attached, just before the native add operation (before newListener notifications). Its returned metadata belongs to that registration slot, including duplicate functions, event names and other emitters; registering additional hooks later does not retroactively affect existing slots. invoke(metadata,fn,receiver,args) wraps the actual listener call; it must be able to invoke fn.apply(receiver,args) exactly once, return its return value or throw the same error. Compose hooks in attachment order, first outermost. The returned metadata need not be serializable. CLS capture records that namespace's active context at registration; a null context leaves emit-time active context unchanged. Context capture is an object reference as in existing bind, not a deep freeze of business values.

Support on/addListener/prependListener/once/prependOnceListener, removeListener/off/removeAllListeners, eventNames/listenerCount/listeners/rawListeners and Symbol event names on real Node EventEmitter. Registrations added before the first binding stay ambient; outside-context registrations stay ambient for that namespace. A captured namespace absent from a later registration must not be accidentally inherited from another registration of the same function. Repeating bindEmitter does not add duplicate hook layers. Multiple bound namespaces must all be active in each callback; timers/Promise continuations created there inherit as normal. After normal return, nested emit or throw, every namespace has the emitting caller's prior active context. Original error identity and receiver/arguments remain intact.

Observable listener semantics must match a fresh unbound native emitter given the same operations, apart from context values: preserve listener order and returned emitter, removal of the last matching native slot, original functions from listeners, original plain functions from rawListeners and native once wrapper with .listener pointing to the original. newListener/removeListener observers see original callback identity. once removes before invoking, including recursive emits. Removing a listener during an emit does not erase it from the current native dispatch snapshot; adding one only affects a later emit. Reentrant newListener may itself register another callback; do not attach the outer registration's metadata to the inner slot. Reentrant emit of the same event and throw must not restore an obsolete _events array and resurrect removed listeners. Private wrappers must not leak through these APIs. Do not add replay, backlog, catchup or asynchronous delivery; emit remains synchronous.

tests/registrations.mjs exports identity(check), native(check), lifecycle(check), each async and with actual check(condition,message) calls. Compare native ordering/meta-events/once wrappers against an unbound control emitter; do not implement the capture policy in a mock emitter. Cover same callback A/B across emitters, C/D on one event, two namespaces, ambient callback, prepend/once, reverse matching removal, same-event nested emit with add/remove, and throw restoration. examples/requests.mjs exports async runRequestExample(), creates the real service from src/server.mjs, submits fixtures/requests.json over HTTP and publishes ready; writes .out/requests.json then reads it back and returns {sync:[[requestId,tenant],...],async:[[requestId,tenant],...]}, derived from actual sync and microtask rows. Expected A/east then B/west in both. Document the regression and the helper API.

## Regression: context belonged to the function object

The upstream `Namespace.bindEmitter` stored capture metadata *on the listener
function itself* (`listener[CONTEXTS_SYMBOL]`). Every registration of the same
function therefore shared one mutable record, and the last registration
overwrote it:

```js
// Request A registers cb while request A is active.
bus.on('result', cb);   // cb[CONTEXTS_SYMBOL] = {namespace, context: A}
// Request B registers the same cb. The function-object record is overwritten.
bus.on('result', cb);   // cb[CONTEXTS_SYMBOL] = {namespace, context: B}

bus.emit('result');
// Both slots run with B, so the A registration reads B's requestId/tenant.
```

The symmetric symptom is one emitter with two registrations of the same
function under contexts C then D: both read the last-written D (in the reported
scenario both read C because the second write happened before C was captured,
but the cause is identical — a single record on the shared function object).

The fix moves metadata from the function object to the *registration slot*. A
binding-aware emitter stores a private dispatcher function in its listener
slot. The dispatcher closes over the metadata captured when that particular
`on`/`addListener`/`once`/... call ran. Because the metadata lives in the
dispatch record rather than on the callback, the same callback can be
registered any number of times, on any number of events and emitters, and each
slot keeps its own namespace context. The private dispatcher never leaks:
`listeners()`/`rawListeners()`, `newListener`/`removeListener` observers,
`removeListener` matching and `listenerCount(type, listener)` all see the
original callback. `once` slots expose a native-style wrapper with
`.listener` pointing at the original, exactly as Node's own `once` does.

## Helper API: `wrapEmitter.registerHooks(emitter, key, {capture, invoke})`

`vendor/emitter-listener/listener.cjs` exports the legacy `wrapEmitter` function
unchanged and adds a registration-aware facility:

- `wrapEmitter.registerHooks(emitter, key, hooks)` returns `emitter`.
- `key` is an object (or function) used for idempotency. Calling
  `registerHooks` again for the same emitter/`key` is a no-op; the hooks from
  the first call stay in force and no extra invocation layer is installed.
- `capture(listener, eventName)` is called once for every hook already attached
  to the emitter, for every future native listener registration, *before* the
  native add (and therefore before `newListener` fires). It may return any
  value; that metadata belongs to just that registration slot. It is never
  copied onto the callback object, so duplicates, other events and other
  emitters are independent.
- `invoke(metadata, fn, receiver, args)` wraps the actual listener call.
  `fn` is a callable that applies the next inner layer (and finally the
  original callback) exactly once. A hook may call
  `Reflect.apply(fn, receiver, args)` and return its value, or throw the same
  error. Arguments and `this` are preserved.
- Hooks compose in attachment order, first attached outermost.
- Hooks attached later never retroactively affect slots captured earlier. A
  registration made before any hook, or with no hook attached at that time,
  stays ambient (invoked with the emit-time environment).
- Only `on`, `addListener`, `prependListener`, `once`, `prependOnceListener`,
  `removeListener`/`off`, `removeAllListeners`, `emit`, `listeners`,
  `rawListeners`, `listenerCount` and `eventNames` semantics on real Node
  `EventEmitter`s are used. `emit` remains synchronous — no replay or
  asynchronous delivery is added.

`Namespace.bindEmitter(emitter)` is now a thin delegation to this facility:

```js
wrapEmitter.registerHooks(emitter, namespace, {
  capture(listener, eventName) {
    return {namespace, context: namespace.active};
  },
  invoke(metadata, fn, receiver, args) {
    if (!metadata.context) return Reflect.apply(fn, receiver, args);
    namespace.enter(metadata.context);
    try {
      return Reflect.apply(fn, receiver, args);
    } catch (exception) {
      exception[ERROR_SYMBOL] = metadata.context;
      throw exception;
    } finally {
      namespace.exit(metadata.context);
    }
  }
});
```

The namespace object is the idempotency key, so repeated `bindEmitter` calls
add no duplicate layers. `context` is the object reference active at registration
time (not a frozen copy of business values), and `null` means "use the
environment active at emit time". Every namespace restores the emitting
caller's prior context after normal return, nested emits and throws. Microtasks,
Promises and timers created inside a callback keep inheriting the captured
context through the existing `async_hooks` machinery.
