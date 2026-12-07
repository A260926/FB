// Like `effect`, but for async callbacks: every dependency notification
// aborts the current run, waits for it and its cleanups to settle, and only
// then starts the next run with the latest complete dependency vector.
export const effectLatest = (stores, callback, { onError = console.error } = {}) => {
  if (!Array.isArray(stores)) stores = [stores]

  let unbinds = []
  let stopped = false
  let stopPromise = null

  let activeRun = null
  let pendingRun = false
  let pumping = false
  let pumpPromise = null
  let lastRunId = 0

  let isAbortError = error =>
    error != null && (error.name === 'AbortError' || error.code === 20)

  let report = (error, phase, run) => {
    onError(error, { phase, run })
  }

  let invalidateActive = () => {
    if (activeRun) {
      activeRun.valid = false
      activeRun.controller.abort()
    }
  }

  let startRun = () => {
    let id = ++lastRunId
    let controller = new AbortController()
    let run = {
      cleanups: [],
      controller,
      error: undefined,
      failed: false,
      id,
      settled: false,
      settledPromise: null,
      valid: true
    }
    activeRun = run

    let context = {
      signal: controller.signal,
      onCleanup(cleanup) {
        if (run.settled) {
          throw new Error(
            'effectLatest: onCleanup() must be called before the run callback settles'
          )
        }
        run.cleanups.push(cleanup)
      },
      publish(fn) {
        if (stopped || run.failed || !run.valid) return false
        fn()
        return true
      }
    }

    // Complete vector snapshot at the moment this run starts.
    let values = stores.map(store => store.get())

    run.settledPromise = (async () => {
      let returned
      try {
        returned = await callback(values, context)
      } catch (error) {
        run.failed = true
        run.error = error
      }
      run.settled = true
      // A returned cleanup registers after every explicit onCleanup().
      if (typeof returned === 'function') run.cleanups.push(returned)
    })()

    run.settledPromise.then(() => {
      if (run.failed) {
        // An aborted run rejecting with its own AbortError is normal
        // cancellation; every other error is reported exactly once.
        if (run.valid || !isAbortError(run.error)) report(run.error, 'run', run.id)
        kick()
      }
    })
  }

  let drainRun = async run => {
    // The callback may ignore cancellation: always wait for it to settle,
    // then release everything it registered, including late registrations.
    await run.settledPromise
    for (let i = run.cleanups.length - 1; i >= 0; i--) {
      try {
        await run.cleanups[i]()
      } catch (error) {
        report(error, 'cleanup', run.id)
      }
    }
    if (activeRun === run) activeRun = null
  }

  let pump = async () => {
    // Yield once so the first run and every re-run start from a microtask:
    // notifications from one synchronous stack or batch merge into a single
    // run instead of reading a mixed vector.
    await null
    try {
      for (;;) {
        let run = activeRun
        if (run && (run.failed || !run.valid)) {
          await drainRun(run)
          continue
        }
        if (stopped || !pendingRun || activeRun) break
        pendingRun = false
        startRun()
      }
    } finally {
      pumping = false
      pumpPromise = null
    }
  }

  let kick = () => {
    if (pumping) return
    pumping = true
    pumpPromise = pump()
  }

  let notify = () => {
    if (stopped) return
    pendingRun = true
    invalidateActive()
    kick()
  }

  try {
    for (let store of stores) unbinds.push(store.listen(notify))
  } catch (error) {
    stopped = true
    for (let unbind of unbinds) unbind()
    throw error
  }
  pendingRun = true
  kick()

  return {
    stop() {
      if (stopPromise) return stopPromise
      stopped = true
      stopPromise = (async () => {
        // Yield so the rest of stop() (unbinds, abort, kick) finishes first;
        // re-entrant stop() calls from unbind hooks see the same promise.
        await null
        let current
        while ((current = pumpPromise)) await current
      })()
      for (let unbind of unbinds) unbind()
      unbinds = []
      invalidateActive()
      kick()
      return stopPromise
    }
  }
}
