import { defer } from './utils.js';

// One monotonic id per session, so a caller can tell two rounds apart even when they target the same
// language (a rapid ja -> ja -> de sequence).
let sessionSequence = 0;

export const LANGUAGE_SWITCH_PENDING = 'pending';
export const LANGUAGE_SWITCH_COMMITTED = 'committed';
export const LANGUAGE_SWITCH_CANCELLED = 'cancelled';
export const LANGUAGE_SWITCH_FAILED = 'failed';

// Reasons used when a session is ended without committing. Kept as stable string codes so tests and
// application code can branch on them without matching an Error message.
export const LANGUAGE_SWITCH_REASON_SUPERSEDED = 'superseded';
export const LANGUAGE_SWITCH_REASON_DESTROYED = 'destroyed';
export const LANGUAGE_SWITCH_REASON_SIGNAL_ABORTED = 'aborted';
export const LANGUAGE_SWITCH_REASON_USER_CANCELLED = 'cancelled';

// Thrown (or carried as `result.reason`) when a language switch session is cancelled. It is never
// thrown from the session promise itself: cancellation is delivered as an explicit result so the
// waiting caller can `await` it and branch on `result.cancelled`.
export class LanguageSwitchCancelledError extends Error {
  constructor(reason) {
    const message =
      reason instanceof Error
        ? reason.message
        : typeof reason === 'string' && reason
          ? reason
          : 'Language switch session was cancelled';
    super(message);
    this.name = 'LanguageSwitchCancelledError';
    this.code = 'LANGUAGE_SWITCH_CANCELLED';
    this.cancelled = true;
    this.reason = reason;
  }
}

// A minimal AbortSignal/AbortController pair for runtimes without the global ones (the supported
// Node versions and every modern browser have them; this only keeps the module self-contained).
const createAbortPair = () => {
  if (typeof AbortController !== 'undefined' && typeof AbortSignal !== 'undefined') {
    const controller = new AbortController();
    return { controller, signal: controller.signal };
  }
  const listeners = new Set();
  const signal = {
    aborted: false,
    reason: undefined,
    addEventListener(type, listener) {
      if (type === 'abort' && typeof listener === 'function') listeners.add(listener);
    },
    removeEventListener(type, listener) {
      if (type === 'abort') listeners.delete(listener);
    },
    dispatchEvent() {
      return true;
    },
  };
  const controller = {
    signal,
    abort(reason) {
      if (signal.aborted) return;
      signal.aborted = true;
      signal.reason = reason;
      listeners.forEach((listener) => {
        try {
          listener({ type: 'abort', target: signal });
        } catch (e) {
          // a user abort listener must not break session settlement
        }
      });
    },
  };
  return { controller, signal };
};

const toCancellationReason = (reason) => {
  if (reason === undefined || reason === null)
    return new LanguageSwitchCancelledError(LANGUAGE_SWITCH_REASON_USER_CANCELLED);
  if (reason instanceof Error) return reason;
  return reason;
};

/**
 * A cancellable language-switch session.
 *
 * A session tracks one `changeLanguage()` round: the namespaces and fallback languages its load
 * round asked the backend for, whether the round may still commit (only the newest pending session
 * of an instance commits), and the explicit outcome delivered to the caller.
 *
 * Cancelling a session never cancels the underlying backend reads: the connector merges equal
 * `lng|ns` requests and shares them between sessions, instances and `cloneInstance()` waiters.
 * Late resources still land in the language cache; a cancelled session simply never applies them
 * as the current language and never emits `languageChanged` for its language.
 *
 * The session is thenable. `changeLanguageSession()` resolves `await session` with the rich
 * {@link LanguageSwitchResult}; the legacy `changeLanguage()` returns a session in `'legacy'`
 * then-mode, where `await session` keeps resolving to the bound `t` function as before. The rich
 * outcome is always available via `session.promise` and `session.result`.
 */
class LanguageSwitchSession {
  constructor({ requestedLng, options = {}, thenMode = 'result' } = {}) {
    this.id = ++sessionSequence;
    this.requestedLng = requestedLng;
    // the resolved code (after supportedLngs / fallback matching); filled once setLng resolves it
    this.lng = typeof requestedLng === 'string' ? requestedLng : undefined;
    this.options = options || {};
    this.thenMode = thenMode === 'legacy' ? 'legacy' : 'result';

    this.status = LANGUAGE_SWITCH_PENDING;
    this.cancelled = false;
    this.committed = false;
    this.failed = false;
    this.settled = false;
    this.reason = undefined;
    this.errors = undefined;
    this.result = undefined;
    // the load round's legacy callback (`changeLanguage(lng, cb)`) has run exactly once
    this.roundSettled = false;

    // Rich outcome: always resolves (never rejects) so callers get an explicit result for every
    // terminal state, including cancellation. `defer()` returns the promise itself with resolve/reject
    // attached, so the deferred object is the promise. Created before signal adoption so an already
    // aborted external signal can settle the session from the constructor.
    this._resultDeferred = defer();
    this.promise = this._resultDeferred;

    // Legacy contract: resolves with the bound t function when the load round settles.
    this._legacyDeferred = defer();
    this.legacyPromise = this._legacyDeferred;

    const abortPair = createAbortPair();
    this._controller = abortPair.controller;
    this.signal = abortPair.signal;

    // adopt an external AbortSignal (`changeLanguageSession(lng, { signal })`)
    const externalSignal = this.options.signal;
    if (externalSignal && typeof externalSignal.addEventListener === 'function') {
      if (externalSignal.aborted) {
        this.cancel(externalSignal.reason ?? LANGUAGE_SWITCH_REASON_SIGNAL_ABORTED);
      } else {
        externalSignal.addEventListener(
          'abort',
          () => this.cancel(externalSignal.reason ?? LANGUAGE_SWITCH_REASON_SIGNAL_ABORTED),
          { once: true },
        );
      }
    }
  }

  get active() {
    return this.status === LANGUAGE_SWITCH_PENDING;
  }

  // True when the session's load round has finished and the commit decision was made.
  get done() {
    return this.settled;
  }

  setTargetLng(lng) {
    if (typeof lng === 'string' && lng) this.lng = lng;
  }

  /**
   * Cancel the session. Idempotent: cancelling an already settled session returns its result.
   * The shared backend requests are left running; their resources are still cached.
   * @param {string|Error|object} [reason]
   * @returns {LanguageSwitchResult}
   */
  cancel(reason) {
    if (this.status !== LANGUAGE_SWITCH_PENDING) return this.result;

    this.status = LANGUAGE_SWITCH_CANCELLED;
    this.cancelled = true;
    this.settled = true;
    this.reason = toCancellationReason(reason);
    if (!this.signal.aborted) this._controller.abort(this.reason);

    this.result = this._buildResult();
    this._resultDeferred.resolve(this.result);
    return this.result;
  }

  markCommitted(lng, t) {
    if (this.status !== LANGUAGE_SWITCH_PENDING) return this.result;
    this.status = LANGUAGE_SWITCH_COMMITTED;
    this.committed = true;
    this.settled = true;
    if (typeof lng === 'string' && lng) this.lng = lng;
    this.result = this._buildResult({ t });
    this._resultDeferred.resolve(this.result);
    return this.result;
  }

  // The load round settled with errors and the configured policy refused to commit the switch.
  markFailed(errors) {
    if (this.status !== LANGUAGE_SWITCH_PENDING) return this.result;
    this.status = LANGUAGE_SWITCH_FAILED;
    this.failed = true;
    this.settled = true;
    this.errors = errors;
    this.result = this._buildResult();
    this._resultDeferred.resolve(this.result);
    return this.result;
  }

  // The round settled but no language could be resolved (e.g. changeLanguage() without a detector
  // and with fallbackLng: false): nothing was committed, and there is no cancellation either.
  markCompleted(t) {
    if (this.status !== LANGUAGE_SWITCH_PENDING) return this.result;
    this.status = 'completed';
    this.settled = true;
    this.result = this._buildResult({ t });
    this._resultDeferred.resolve(this.result);
    return this.result;
  }

  // Resolves the legacy `changeLanguage()` promise with the dynamic bound t wrapper.
  resolveLegacyT(t) {
    this._legacyDeferred.resolve(t);
  }

  _buildResult(extra = {}) {
    const result = {
      session: this,
      id: this.id,
      status: this.status,
      // discriminant booleans, also accepting the common `{ cancelled: true }` assertion style
      ok: this.status === LANGUAGE_SWITCH_COMMITTED,
      cancelled: this.cancelled,
      canceled: this.cancelled,
      committed: this.committed,
      failed: this.failed,
      pending: false,
      lng: this.lng,
      requestedLng: this.requestedLng,
    };
    if (this.cancelled) result.reason = this.reason;
    if (this.failed) result.errors = this.errors;
    if (extra.t) result.t = extra.t;
    return result;
  }

  // Thenable surface. In 'result' mode `await session` yields the rich outcome; in 'legacy' mode
  // it yields the bound t function, matching the historical `changeLanguage()` return.
  then(onFulfilled, onRejected) {
    return (this.thenMode === 'legacy' ? this.legacyPromise : this.promise).then(
      onFulfilled,
      onRejected,
    );
  }

  catch(onRejected) {
    return (this.thenMode === 'legacy' ? this.legacyPromise : this.promise).catch(onRejected);
  }

  finally(onFinally) {
    return (this.thenMode === 'legacy' ? this.legacyPromise : this.promise).finally(onFinally);
  }
}

export default LanguageSwitchSession;
