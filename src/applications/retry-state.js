// Per-application bookkeeping for the public retryApplication() API.
//
// State is kept in a WeakMap keyed by the exact registered application object.
// This is important for the unregister + re-register with the same name scenario:
// the new registration is a brand new object with a fresh record, and a retry
// round that was started for the old object can never touch the new one.

const retryStates = new WeakMap();

export function getRetryState(app) {
  let state = retryStates.get(app);
  if (!state) {
    state = {
      // The outcome of the most recent failure round. retryApplication() only
      // accepts the specific case where the mount lifecycle rejected and the
      // compensatory unmount of the application AND all of its child parcels
      // fully succeeded. Anything else leaves the app non-retryable.
      lastFailure: null,
      // The round currently driving this application. Every concurrent caller
      // of retryApplication() for the same app shares this one round/promise.
      activeRound: null,
    };
    retryStates.set(app, state);
  }
  return state;
}

// Records a mount lifecycle rejection together with the compensatory cleanup
// promise started by lifecycles/mount.js. The cleanup outcome is observed
// without changing the existing mount failure chain or its error handling.
export function recordMountFailure(app, error, cleanupPromise, options = {}) {
  const state = getRetryState(app);
  const failure = {
    // A die-on-timeout rejection is a timeout, not an explicit rejection from
    // the application's own mount promise, so it is not retryable.
    kind: options.timedOut ? "mount-timeout" : "mount-rejected",
    error,
    cleanupSucceeded: false,
  };
  state.lastFailure = failure;

  if (cleanupPromise && typeof cleanupPromise.then === "function") {
    Promise.resolve(cleanupPromise).then(
      () => {
        failure.cleanupSucceeded = true;
      },
      () => {
        failure.cleanupSucceeded = false;
      }
    );
  }

  return failure;
}

// Records any other failure that puts an application into a broken/error state
// (bootstrap rejection/timeout, invalid loader output, loader rejection,
// activeWhen throw, unmount/unload or child parcel cleanup failure).
export function recordFailure(app, kind, error) {
  const state = getRetryState(app);
  state.lastFailure = { kind, error, cleanupSucceeded: false };
  return state.lastFailure;
}

export function getLastFailure(app) {
  return getRetryState(app).lastFailure;
}

export function clearLastFailure(app) {
  getRetryState(app).lastFailure = null;
}

export function isRetryableFailure(app) {
  const failure = getLastFailure(app);
  return Boolean(
    failure &&
      failure.kind === "mount-rejected" &&
      failure.cleanupSucceeded === true
  );
}

// True while a retry round owns the application. The routing pipeline uses this
// to avoid loading/mounting/unmounting the same app concurrently with a retry.
export function isRetryRoundInProgress(app) {
  const state = retryStates.get(app);
  return Boolean(state && state.activeRound);
}

// Starts (or joins) the shared retry round for an application.
export function startRetryRound(app) {
  const state = getRetryState(app);
  if (state.activeRound) {
    return state.activeRound;
  }

  let resolve, reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  const round = {
    promise,
    resolve,
    reject,
    cancelled: false,
  };
  state.activeRound = round;
  return round;
}

// Settles the shared promise returned to all retryApplication() callers and
// releases the application so a later round can start.
export function finishRetryRound(app, round, outcome, value) {
  const state = getRetryState(app);
  if (state.activeRound === round) {
    state.activeRound = null;
  }
  if (outcome === "fulfilled") {
    round.resolve(value);
  } else {
    round.reject(value);
  }
}

// Unregister calls this to reject every waiter of an in-flight retry. The round
// object stays active until the orphaned loader/lifecycle work settles so that
// reroute keeps ignoring the app and late callers join the cancelled round.
export function cancelRetryRound(app, error) {
  const state = getRetryState(app);
  const round = state.activeRound;
  if (!round) {
    return false;
  }
  round.cancelled = true;
  round.reject(error);
  return true;
}

// The orchestration checks this after every await so that a cancelled round
// (unregister) or a superseded round never drives lifecycles or mounts.
export function isRetryRoundCurrent(app, round) {
  const state = getRetryState(app);
  return state.activeRound === round && !round.cancelled;
}
