# retryApplication

`retryApplication(appName: string): Promise<void>` re-opens a registered
application whose mount failed, without refreshing the page and without
unregistering and re-registering the application. It is intended for an
application shell that renders a **"重新打开这块区域 / Retry this area"**
button inside an error boundary around a micro-frontend region.

```js
import { retryApplication, getAppStatus } from "single-spa";

async function onRetryClicked(appName) {
  try {
    await retryApplication(appName);
    // The application is loaded and, when its activeWhen matches the current
    // URL, bootstrapped and mounted again.
  } catch (err) {
    // The failure was not recoverable, or the new attempt failed again.
    // Keep the original error UI / disabled button state.
    console.error(err);
  }
}
```

## When a retry is allowed

`retryApplication` only recovers the following, very specific failure
sequence for the application object that is still in the registry:

1. The application's **mount lifecycle promise explicitly rejected** (or its
   mount lifecycle function threw, which single-spa converts into a
   rejection).
2. single-spa's existing mount-failure cleanup then ran **to completion
   successfully**: the application's own `unmount` lifecycle resolved, and
   `unmount` of **every child parcel** owned by the application resolved.

The eligibility decision is based on the recorded failure round, **not** on
the `SKIP_BECAUSE_BROKEN` status alone. The following situations are rejected
with a rejected promise and the application is left exactly as it was:

- `bootstrap` rejection or bootstrap timeout (including `dieOnTimeout`);
- a `mount` timeout with `dieOnTimeout` — the rejection comes from
  single-spa's timeout race, not from the application's own mount promise;
- load failure, including the loader rejecting, the loader not returning a
  promise, or the resolved module lacking valid `bootstrap`/`mount`/`unmount`
  functions;
- an error thrown by the application's `activeWhen` function;
- failure of the application's `unmount` lifecycle;
- failure of the `unload` lifecycle;
- failure of a child parcel's unmount during cleanup (or failure of the
  parent unmount while cleaning up after a mount failure);
- any other `SKIP_BECAUSE_BROKEN` / `LOAD_ERROR` state not produced by the
  exact mount-rejection-plus-successful-cleanup sequence above.

The cleanup that already ran for the original mount failure is **never
executed a second time** by a successful retry: the retry goes straight to
calling the original loader again.

## What a retry does

- The **same application object** in the registry is recovered. There is no
  `unregisterApplication` / `registerApplication` cycle, so the registration,
  `activeWhen`, `customProps`, and the application's registry identity are
  preserved.
- The **original loading function** (`app` / the loader passed to
  `registerApplication`) is called again and its result is validated through
  the same loading pipeline as a normal routing change. Fresh lifecycle
  functions are used for the new round.
- The returned promise resolves after this new load and **the lifecycles that
  are required at that moment** finish:
  - if the application is active for the current URL when the new loader
    resolves, it is bootstrapped and mounted (with the same activity
    double-check used by ordinary routing);
  - if the user navigated away while the loader was pending, the application
    is left in the loaded `NOT_BOOTSTRAPPED` state. It is bootstrapped and
    mounted by the normal routing pipeline the next time its route becomes
    active — it never mounts at the old URL ("ghost mount").
- Other mounted applications keep their existing instances and DOM; the retry
  only drives the one application named in the call.

## Concurrency and failure records

- Repeated clicks on the same application while a retry round is running
  share the **same round and the same returned promise**; every caller waits
  for the identical outcome. The loader is invoked only once per round.
- On success the previous failure record is cleared.
- If the new loader or a new lifecycle fails, the new round's failure reason
  is retained and the error continues to flow through the existing error
  handling entry point (`addErrorHandler` / the default thrown error). Whether
  another retry is allowed afterwards is decided by the same rules above: a
  new mount rejection with fully successful cleanup is retryable again; any
  other new failure is not.

## Unregister during a retry

If `unregisterApplication(appName)` is called while a retry is in flight, all
waiters of that retry reject. A late resolution of the old loader cannot
bootstrap or mount the detached application, and it cannot affect a
**new** application registered with the same name afterwards: each
registration is a distinct application object with its own retry state.

## Notes for shell authors

- Show the retry button only for regions whose error boundary observed a
  mount failure; call `retryApplication` from the button and await it. On
  rejection, keep the error state and surface the error (single-spa already
  delivered lifecycle/loader errors to registered error handlers).
- Because route changes are evaluated at the end of the reload, a retry
  started on a route the user has since left will simply leave the
  application loaded and ready for its next visit; no page refresh is needed
  in either case.
- This API does not change single-spa's default failure isolation: when
  `retryApplication` is never called, failed applications continue to behave
  exactly as before (they are isolated in `SKIP_BECAUSE_BROKEN` until
  unregistered or reloaded through the normal mechanisms).
