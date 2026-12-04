import { getRawAppData } from "./apps.js";
import {
  toName,
  shouldBeActive,
  LOAD_ERROR,
  SKIP_BECAUSE_BROKEN,
} from "./app.helpers.js";
import { toLoadPromise } from "../lifecycles/load.js";
import { toBootstrapPromise } from "../lifecycles/bootstrap.js";
import { toMountPromise } from "../lifecycles/mount.js";
import { formatErrorMessage } from "./app-errors.js";
import {
  getRetryState,
  isRetryableFailure,
  startRetryRound,
  finishRetryRound,
  isRetryRoundCurrent,
  clearLastFailure,
  getLastFailure,
} from "./retry-state.js";

/**
 * Re-opens a registered application whose mount failed in the one recoverable
 * configuration: the mount lifecycle promise rejected and single-spa's
 * compensatory cleanup of the application and every child parcel completed
 * successfully.
 *
 * The same application object still in the registry is recovered: its original
 * loading function is called again to obtain fresh lifecycles, after which
 * bootstrap/mount run only if the application is active for the current URL at
 * that moment. Other mounted applications are never touched.
 *
 * Concurrent calls for the same application share the single retry round and
 * its outcome. The returned promise resolves with undefined once the new load
 * and the lifecycles currently required have completed, and rejects when the
 * application is not eligible, when the retry round fails again, or when the
 * application is unregistered while the retry is in flight.
 */
export function retryApplication(appName) {
  if (typeof appName !== "string" || appName.length === 0) {
    return Promise.reject(
      Error(
        formatErrorMessage(
          47,
          __DEV__ && `retryApplication requires a non-empty string 'appName'`
        )
      )
    );
  }

  const app = findRegisteredApp(appName);
  if (!app) {
    return Promise.reject(
      Error(
        formatErrorMessage(
          45,
          __DEV__ &&
            `Could not retry application '${appName}' because no such application has been registered`,
          appName
        )
      )
    );
  }

  const state = getRetryState(app);

  // Duplicate clicks while a round is running join that exact round.
  if (state.activeRound) {
    return state.activeRound.promise;
  }

  // Eligibility is decided from the precise failure record, never from the
  // SKIP_BECAUSE_BROKEN status alone.
  if (!isRetryableFailure(app)) {
    return Promise.reject(
      createNotRetryableError(appName, getLastFailure(app))
    );
  }

  const round = startRetryRound(app);

  runRetryRound(app, round).then(
    () => finishRetryRound(app, round, "fulfilled"),
    (err) => finishRetryRound(app, round, "rejected", err)
  );

  return round.promise;
}

function findRegisteredApp(appName) {
  const apps = getRawAppData();
  for (let i = 0; i < apps.length; i++) {
    if (toName(apps[i]) === appName) {
      return apps[i];
    }
  }
  return null;
}

function isStillRegistered(app) {
  return getRawAppData().indexOf(app) !== -1;
}

// Drives one recovery round. Every await point re-validates the round so that an
// unregister (which cancels the round and removes the app from the registry)
// prevents late loader results from bootstrapping or mounting the detached app.
function runRetryRound(app, round) {
  // Force a fresh invocation of the original loader and run it through the same
  // validation and error-handling pipeline as ordinary routing. toLoadPromise
  // normally no-ops for SKIP_BECAUSE_BROKEN apps, hence the force flag.
  return toLoadPromise(app, true).then(() => {
    if (!isRoundUsable(app, round)) {
      return;
    }

    if (app.status === LOAD_ERROR || app.status === SKIP_BECAUSE_BROKEN) {
      throw recordedError(app);
    }

    // The loader may have been waiting while the user switched routes. The
    // activity decision is made against the URL at completion time.
    if (!activityAllows(app)) {
      // Freshly loaded but no longer active: stay in NOT_BOOTSTRAPPED so the
      // normal routing pipeline mounts it on a later visit. No ghost mount.
      clearLastFailure(app);
      return;
    }

    return toBootstrapPromise(app).then(() => {
      if (!isRoundUsable(app, round)) {
        return;
      }

      if (app.status === SKIP_BECAUSE_BROKEN) {
        throw recordedError(app);
      }

      // Re-check activity after bootstrap, mirroring tryToBootstrapAndMount.
      if (!activityAllows(app)) {
        // Bootstrapped but the route moved again: NOT_MOUNTED is ready for
        // the next routing change to mount it.
        clearLastFailure(app);
        return;
      }

      return toMountPromise(app).then(() => {
        if (!isRoundUsable(app, round)) {
          return;
        }

        if (app.status === SKIP_BECAUSE_BROKEN) {
          // The new mount failed (and its cleanup ran via the existing mount
          // failure path). The fresh failure record decides whether another
          // retry is allowed.
          throw recordedError(app);
        }

        // The recovery succeeded; the previous round's failure is obsolete.
        clearLastFailure(app);
      });
    });
  });
}

function isRoundUsable(app, round) {
  return isRetryRoundCurrent(app, round) && isStillRegistered(app);
}

// Evaluates activeWhen for the current location. An activeWhen throw is already
// routed through handleAppError and marks the app broken; in that case the
// round fails with the recorded activity error instead of being treated as
// "inactive, leave it loaded".
function activityAllows(app) {
  const active = shouldBeActive(app);
  if (app.status === SKIP_BECAUSE_BROKEN) {
    throw recordedError(app);
  }
  return active;
}

function recordedError(app) {
  const failure = getLastFailure(app);
  if (failure && failure.error) {
    return failure.error instanceof Error
      ? failure.error
      : Error(String(failure.error));
  }
  return Error(
    formatErrorMessage(
      44,
      __DEV__ &&
        `retryApplication('${toName(
          app
        )}') failed, but no failure reason was recorded`
    )
  );
}

function createNotRetryableError(appName, failure) {
  let reason;

  if (!failure) {
    reason =
      "the application is not in a failed state that retryApplication can recover";
  } else {
    switch (failure.kind) {
      case "mount-rejected":
        reason = failure.cleanupSucceeded
          ? "the mount failure cleanup did not finish"
          : "the cleanup after its mount failure (parent application and all child parcels) did not succeed";
        break;
      case "mount-timeout":
        reason = "its mount lifecycle timed out";
        break;
      case "bootstrap-rejected":
        reason = "its bootstrap lifecycle rejected or timed out";
        break;
      case "invalid-lifecycle":
        reason = "its loader resolved with invalid lifecycle functions";
        break;
      case "invalid-loader":
        reason = "its loading function did not return a promise";
        break;
      case "load-error":
        reason = "its loader rejected";
        break;
      case "activity-error":
        reason = "its activeWhen function threw an error";
        break;
      case "unmount-failed":
        reason = "its unmount lifecycle failed";
        break;
      case "child-parcel-cleanup-failed":
        reason = "a child parcel failed to unmount during cleanup";
        break;
      case "unload-failed":
        reason = "its unload lifecycle failed";
        break;
      default:
        reason = `its last failure (${failure.kind}) is not retryable`;
    }
  }

  return Error(
    formatErrorMessage(
      44,
      __DEV__ &&
        `retryApplication('${appName}') refused: ${reason}. Only a mount promise rejection followed by fully successful cleanup of the application and all of its child parcels can be retried.`
    )
  );
}
