/**
 * Cancellable timer handle.
 */
export type NotyfTimerHandle = () => void;

/**
 * Runs `callback` after `delay` milliseconds and returns a handle that cancels
 * it. The timer function is resolved lazily on every call so a controllable
 * clock installed before or after construction is honoured. The ambient
 * `setTimeout` is preferred (that is `window.setTimeout` in browsers, and the
 * object a fake-timer library replaces in Node); `window` is only a fallback
 * for runtimes where no ambient timer exists.
 */
export function scheduleTimeout(delay: number, callback: () => void): NotyfTimerHandle {
  const hasAmbient = typeof setTimeout === 'function' && typeof clearTimeout === 'function';
  const hasWindow = typeof window !== 'undefined' && typeof window.setTimeout === 'function';

  if (!hasAmbient && !hasWindow) {
    // Last resort for runtimes without timers: run synchronously rather than
    // leaving a notification permanently stuck.
    callback();
    return () => undefined;
  }

  let done = false;
  let id: any;

  const fire = () => {
    if (done) {
      return;
    }
    done = true;
    callback();
  };

  try {
    if (hasAmbient) {
      id = setTimeout(fire, delay);
    } else {
      id = window.setTimeout(fire, delay);
    }
  } catch (e) {
    fire();
  }

  return () => {
    if (done) {
      return;
    }
    done = true;
    try {
      if (hasAmbient) {
        clearTimeout(id);
      } else {
        window.clearTimeout(id);
      }
    } catch (e) {
      // Clearing an already-fired timer is a no-op in every runtime.
    }
  };
}
