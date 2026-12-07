/**
 * @module
 * Stream utility.
 */

                                                             

                             
                       
                        
                     
                  
 

/**
 * Create the reason shared by a cancellation whose caller did not provide one.
 */
const createAbortError = ()               =>
  new DOMException('The operation was aborted.', 'AbortError')

export class StreamingApi {
          writer                                         
          encoder             
          writable                
          abortSubscribers                      = []
  responseReadable                
  /**
   * Whether the stream has been aborted.
   */
  aborted          = false
  /**
   * Whether the stream has been closed normally.
   */
  closed          = false
  /**
   * The reason of the first observed cancellation. The same value is passed
   * to every cleanup handler and to the cancel of any stream being piped.
   * Later cancellation sources cannot replace it.
   */
          _abortReason          = undefined
  get abortReason()          {
    return this._abortReason
  }

          reader                             
          outerController                                             
                   activePulls                     = new Set()
          abortPromise                           
                   runningCleanups                     = new Set()
          detachSignal                          

  constructor(
    writable                ,
    readable                ,
    signal              
  ) {
    this.writable = writable
    this.writer = writable.getWriter()
    this.encoder = new TextEncoder()

    const reader = readable.getReader()
    this.reader = reader

    // In case the user disconnects, cancel the transform's readable side with
    // the same reason. This errors the writable side, so pending writes settle
    // and a piped upstream receives the cancel exactly once.
    this.abortSubscribers.push(
      this.createSubscription((reason) => reader.cancel(reason))
    )

    this.responseReadable = new ReadableStream({
      start: (controller) => {
        this.outerController = controller
      },
      pull: (controller) => {
        // A pull must never reject: the abort promise waits on these, and a
        // controller that is already errored or closed makes further ops throw.
        const pull = (async () => {
          try {
            const { done, value } = await reader.read()
            try {
              if (done) {
                controller.close()
              } else {
                controller.enqueue(value)
              }
            } catch {
              // The controller was already errored by a cancellation.
            }
          } catch (reason) {
            // The transform was errored: surface the same reason instead of
            // leaving a pending consumer read waiting forever.
            try {
              controller.error(reason)
            } catch {
              // The controller is already closed, errored or canceled.
            }
          }
        })()
        this.activePulls.add(pull)
        pull.finally(() => this.activePulls.delete(pull))
        return pull
      },
      cancel: (reason) => {
        if (this.closed) {
          return
        }
        // The returned promise makes Response.body.cancel() wait until the
        // whole cleanup has settled.
        return this.abort(reason)
      },
    })

    if (signal) {
      const onSignalAbort = () => {
        this.abort(signal.reason)
      }
      if (signal.aborted) {
        // A request that was already canceled still runs the business
        // callback, but the stream it receives is already aborted.
        this.abort(signal.reason)
      } else {
        signal.addEventListener('abort', onSignalAbort)
        this.detachSignal = () => signal.removeEventListener('abort', onSignalAbort)
      }
    }
  }

          createSubscription(handler              )                    {
    let resolve            
    const promise = new Promise      ((res) => {
      resolve = res
    })
    return { handler, promise, resolve: resolve , running: false }
  }

  /**
   * Start a registered cleanup once, with the first cancellation reason.
   * Failures never reject the subscription promise or block other cleanups.
   */
          startSubscriber(entry                   , reason         )       {
    if (entry.running) {
      return
    }
    entry.running = true
    const task = Promise.resolve()
      .then(() => entry.handler(reason))
      .catch(() => {
        // Ignore both synchronous throws and asynchronous rejections so a
        // failing cleanup cannot surface as an unhandled rejection.
      })
      .then(() => {
        this.runningCleanups.delete(task)
        entry.resolve()
      })
    this.runningCleanups.add(task)
  }

  async write(input                     )                        {
    try {
      if (typeof input === 'string') {
        input = this.encoder.encode(input)
      }
      await this.writer.write(input)
    } catch {
      // Do nothing. If you want to handle errors, create a stream by yourself.
    }
    return this
  }

  async writeln(input        )                        {
    await this.write(input + '\n')
    return this
  }

  sleep(ms        )                   {
    return new Promise((res) => setTimeout(res, ms))
  }

  async close() {
    if (this.closed || this.aborted) {
      return
    }
    this.closed = true
    this.detachSignal?.()
    // Subscriptions that never ran do not run on a normal close; settle their
    // promises so awaiting callers are released.
    for (const entry of this.abortSubscribers) {
      if (!entry.running) {
        entry.resolve()
      }
    }
    try {
      await this.writer.close()
    } catch {
      // Do nothing. If you want to handle errors, create a stream by yourself.
    }
  }

  async pipe(body                ) {
    this.writer.releaseLock()
    try {
      await body.pipeTo(this.writable, { preventClose: true, preventAbort: true })
    } catch (err) {
      if (this.aborted) {
        // The destination was canceled: always surface the first cancellation
        // reason, even if the upstream failed around the same time.
        throw this.abortReason
      }
      throw err
    } finally {
      if (!this.aborted) {
        this.writer = this.writable.getWriter()
      }
    }
  }

  /**
   * Register a cleanup handler.
   *
   * Returns a promise that fulfills when this subscription's run has finished.
   * Before cancellation it waits; after a normal close it fulfills without
   * running the handler; after an abort it runs once with the abort reason,
   * even when the abort cleanup has already settled.
   */
  onAbort(listener              )                {
    if (this.closed) {
      return Promise.resolve()
    }
    const entry = this.createSubscription(listener)
    this.abortSubscribers.push(entry)
    if (this.aborted) {
      this.startSubscriber(entry, this.abortReason)
    }
    return entry.promise
  }

  /**
   * Abort the stream.
   *
   * Request.signal, Response.body.cancel(reason) and explicit calls compete
   * for the same cancellation: the first observed reason wins, is shared by
   * every cleanup handler and piped upstream, and cannot be overridden.
   * Repeated calls return the same promise, which fulfills once every cleanup
   * (including cleanups registered while this one is running) has settled.
   * Cleanup failures are never rethrown to the caller.
   */
  abort(reason          )                {
    if (this.closed) {
      return (this.abortPromise ??= Promise.resolve())
    }
    if (this.abortPromise !== undefined) {
      return this.abortPromise
    }

    this.aborted = true
    this._abortReason = reason === undefined ? createAbortError() : reason
    const abortReason = this._abortReason

    // Tear the response side down deterministically with the winning reason.
    // Erroring discards any chunk buffered ahead of a disconnected consumer,
    // ends pending reads, and guarantees no pull runs against a released lock.
    try {
      this.outerController?.error(abortReason)
    } catch {
      // The controller was already closed or canceled by the consumer.
    }

    // Start the already registered handlers synchronously, in registration order.
    for (const entry of this.abortSubscribers) {
      this.startSubscriber(entry, abortReason)
    }

    this.abortPromise = (async () => {
      try {
        // Handlers registered while cleanup is still running join this wait.
        while (this.runningCleanups.size > 0) {
          await Promise.all([...this.runningCleanups])
        }
        // Let any pull whose read settled with the cancel in the same turn
        // finish, so the reader lock is released only after it is done.
        while (this.activePulls.size > 0) {
          await Promise.allSettled([...this.activePulls])
        }
      } finally {
        this.detachSignal?.()
        // Release the framework locks. While a pipe is running this only
        // touches the detached writer, so the pipe keeps its lock; pipe() then
        // skips re-acquiring one after cancellation.
        try {
          this.writer.releaseLock()
        } catch {
          // The lock is no longer held.
        }
        try {
          this.reader.releaseLock()
        } catch {
          // A pull is still settling or the lock was already released.
        }
      }
    })()
    return this.abortPromise
  }
}
