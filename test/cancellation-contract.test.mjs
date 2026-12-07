import test from 'node:test'
import assert from 'node:assert/strict'
import { Hono } from '../.task-build/src/hono.mjs'
import { StreamingApi } from '../.task-build/src/utils/stream.mjs'
import { stream, streamText, streamSSE } from '../.task-build/src/helper/streaming/index.mjs'

const deferred = () => {
  let resolve, reject
  const promise = new Promise((res, rej) => {
    resolve = res
    reject = rej
  })
  return { promise, resolve, reject }
}
const bytes = (s) => new TextEncoder().encode(s)
const decode = (chunks) => new TextDecoder().decode(Buffer.concat(chunks.map((c) => Buffer.from(c))))
const readAll = async (body) => {
  const reader = body.getReader()
  const chunks = []
  for (;;) {
    const { done, value } = await reader.read()
    if (done) break
    chunks.push(value)
  }
  reader.releaseLock()
  return decode(chunks)
}

// A failing cleanup must never surface as an unhandled rejection.
let unhandled = 0
process.on('unhandledRejection', (reason) => {
  unhandled++
  console.error('UNHANDLED REJECTION', reason)
})

test('explicit abort keeps the first reason, shares one promise and runs cleanups in order', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  const ready = deferred()
  const seen = []
  app.get('/a', (c) =>
    stream(c, async (st) => {
      api = st
      ready.resolve()
      st.onAbort((reason) => seen.push(['first', reason]))
      st.onAbort((reason) => seen.push(['second', reason]))
      await new Promise(() => {})
    })
  )
  const response = await app.fetch(new Request('http://example.test/a'))
  await ready.promise
  // Keep the response readable but do not drain it.
  response.body.getReader()

  const first = { tag: 'first-reason' }
  const abortPromise = api.abort(first)
  assert.equal(api.aborted, true)
  assert.equal(api.closed, false)
  assert.equal(api.abortReason, first)

  // A competing source arriving later cannot override the winner.
  const second = { tag: 'second-reason' }
  const again = api.abort(second)
  assert.equal(again, abortPromise, 'repeated abort returns the same promise')
  await abortPromise

  assert.equal(seen.length, 2)
  assert.equal(seen[0][0], 'first')
  assert.equal(seen[0][1], first, 'first handler receives first reason by identity')
  assert.equal(seen[1][0], 'second')
  assert.equal(seen[1][1], first, 'second handler receives the same reason by identity')
  assert.equal(api.abortReason, first)
})

test('abort without a reason creates one shared AbortError DOMException', { timeout: 5000 }, async () => {
  const { readable, writable } = new TransformStream()
  const api = new StreamingApi(writable, readable)
  const reasons = []
  api.onAbort((reason) => reasons.push(reason))
  api.onAbort((reason) => reasons.push(reason))
  await api.abort()
  assert.ok(api.abortReason instanceof DOMException)
  assert.equal(api.abortReason.name, 'AbortError')
  assert.equal(reasons.length, 2)
  assert.equal(reasons[0], api.abortReason, 'a single instance is shared')
  assert.equal(reasons[1], api.abortReason)
})

test('Response.body.cancel(reason) reaches cleanups by identity and waits for them to settle', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  let resolveCleanup
  const cleanupStarted = deferred()
  app.get('/b', (c) =>
    stream(c, async (st) => {
      api = st
      st.onAbort(
        (reason) =>
          new Promise((resolve) => {
            cleanupStarted.resolve(reason)
            resolveCleanup = resolve
          })
      )
      await new Promise(() => {})
    })
  )
  const response = await app.fetch(new Request('http://example.test/b'))
  const reader = response.body.getReader()
  void reader.read()

  const reason = { tag: 'body-cancel' }
  let cancelSettled = false
  const cancelPromise = reader.cancel(reason).then(() => {
    cancelSettled = true
  })
  const observed = await cleanupStarted.promise
  assert.equal(observed, reason, 'cleanup receives the body.cancel reason by identity')
  await Promise.resolve()
  assert.equal(cancelSettled, false, 'body.cancel stays pending while cleanup runs')
  assert.equal(api.abortReason, reason)

  resolveCleanup()
  await cancelPromise
  assert.equal(cancelSettled, true, 'body.cancel resolves only after cleanup settles')
  assert.equal(api.aborted, true)
  assert.equal(api.closed, false)
  reader.releaseLock()
})

test('Request.signal abort reaches the stream on every runtime, winning over later sources', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  const ready = deferred()
  const cleanupReason = deferred()
  app.get('/s', (c) =>
    stream(c, async (st) => {
      api = st
      ready.resolve()
      st.onAbort((reason) => cleanupReason.resolve(reason))
      await new Promise(() => {})
    })
  )
  const controller = new AbortController()
  const response = await app.fetch(new Request('http://example.test/s', { signal: controller.signal }))
  await ready.promise
  const reader = response.body.getReader()

  const signalReason = { tag: 'signal' }
  controller.abort(signalReason)
  // A later explicit abort and a best-effort body cancel must not replace the
  // signal reason. The body stream is already errored by the signal, so its
  // cancel settles against the same reason rather than overriding it.
  const explicitPromise = api.abort({ tag: 'explicit' })
  const bodyPromise = reader
    .cancel({ tag: 'body' })
    .then(
      () => undefined,
      (error) => assert.equal(error, signalReason, 'body cancel keeps the signal reason')
    )

  assert.equal(await cleanupReason.promise, signalReason)
  await Promise.all([explicitPromise, bodyPromise])
  assert.equal(api.abortReason, signalReason)
  assert.equal(api.abort(), explicitPromise, 'repeated explicit aborts share one promise')
  reader.releaseLock()
})

test('the first observed source wins when explicit abort and the signal compete in both orders', { timeout: 5000 }, async () => {
  // Signal first, explicit second.
  {
    const app = new Hono()
    let api
    const ready = deferred()
    const seen = deferred()
    app.get('/x', (c) =>
      stream(c, async (st) => {
        api = st
        ready.resolve()
        st.onAbort((reason) => seen.resolve(reason))
        await new Promise(() => {})
      })
    )
    const controller = new AbortController()
    await app.fetch(new Request('http://example.test/x', { signal: controller.signal }))
    await ready.promise
    const signalReason = { tag: 'signal-first' }
    controller.abort(signalReason)
    await api.abort({ tag: 'explicit-second' })
    assert.equal(await seen.promise, signalReason)
    assert.equal(api.abortReason, signalReason)
  }
  // Explicit first, signal second.
  {
    const app = new Hono()
    let api
    const ready = deferred()
    const seen = deferred()
    app.get('/y', (c) =>
      stream(c, async (st) => {
        api = st
        ready.resolve()
        st.onAbort((reason) => seen.resolve(reason))
        await new Promise(() => {})
      })
    )
    const controller = new AbortController()
    await app.fetch(new Request('http://example.test/y', { signal: controller.signal }))
    await ready.promise
    const explicitReason = { tag: 'explicit-first' }
    await api.abort(explicitReason)
    controller.abort({ tag: 'signal-second' })
    assert.equal(await seen.promise, explicitReason)
    assert.equal(api.abortReason, explicitReason)
  }
})

test('a pre-cancelled Request still runs the callback once on an already-aborted stream', { timeout: 5000 }, async () => {
  for (const [name, helper] of [
    ['stream', stream],
    ['streamText', streamText],
    ['streamSSE', streamSSE],
  ]) {
    const app = new Hono()
    let calls = 0
    let api
    const cleanup = deferred()
    app.get('/p', (c) =>
      helper(c, async (st) => {
        api = st
        calls++
        assert.equal(st.aborted, true, 'callback observes an already aborted stream')
        st.onAbort(() => cleanup.resolve())
        await st.write('not emitted')
        if (helper === streamSSE) {
          await st.writeSSE({ data: 'not emitted either' })
        }
      })
    )
    const controller = new AbortController()
    const reason = { tag: 'pre-cancelled-' + name }
    controller.abort(reason)
    const response = await app.fetch(new Request('http://example.test/p', { signal: controller.signal }))

    await cleanup.promise
    assert.equal(calls, 1, 'business callback runs exactly once')
    assert.equal(api.aborted, true)
    assert.equal(api.closed, false)
    assert.equal(api.abortReason, reason)

    const reader = response.body.getReader()
    // A stream torn down by request cancellation errors its consumer with the
    // same reason rather than emitting the buffered or later writes.
    await assert.rejects(reader.read(), (error) => {
      assert.equal(error, reason, 'the aborted body surfaces the signal reason by identity')
      return true
    })
    reader.releaseLock()
  }
})

test('a write stuck in backpressure settles when the stream is aborted without a consumer', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  const ready = deferred()
  app.get('/w', (c) =>
    stream(c, async (st) => {
      api = st
      ready.resolve()
      await st.write('queued')
      await st.write('blocked')
    })
  )
  const response = await app.fetch(new Request('http://example.test/w'))
  await ready.promise
  // Never attach a reader: backpressure never clears on its own.
  let writeSettled = false
  const blocked = api.write('another blocked write').then(() => {
    writeSettled = true
  })
  await new Promise((resolve) => setTimeout(resolve, 10))
  assert.equal(writeSettled, false, 'write is held by backpressure')

  const reason = { tag: 'backpressure' }
  await api.abort(reason)
  await blocked
  assert.equal(writeSettled, true, 'the blocked write settles after cancellation without throwing')

  // Writes after cancellation fulfill but output nothing: the response side is
  // errored with the reason, so a fresh consumer read rejects by identity.
  await api.write('after abort')
  const reader = response.body.getReader()
  await assert.rejects(reader.read(), (error) => {
    assert.equal(error, reason)
    return true
  })
  reader.releaseLock()
  assert.equal(api.abortReason, reason)
})

test('a writeSSE stuck in backpressure settles on Request.signal abort', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  const ready = deferred()
  let blockedSettled = false
  const blocked = deferred()
  app.get('/sse', (c) =>
    streamSSE(c, async (st) => {
      api = st
      ready.resolve()
      await st.writeSSE({ data: 'queued' })
      st.writeSSE({ data: 'blocked' }).then(() => {
        blockedSettled = true
        blocked.resolve()
      })
      await new Promise(() => {})
    })
  )
  const controller = new AbortController()
  const response = await app.fetch(new Request('http://example.test/sse', { signal: controller.signal }))
  await ready.promise
  response.body.getReader() // acquired but never read, so backpressure remains
  await new Promise((resolve) => setTimeout(resolve, 10))
  assert.equal(blockedSettled, false, 'writeSSE is held by backpressure')

  controller.abort({ tag: 'sse-backpressure' })
  await blocked.promise
  assert.equal(blockedSettled, true)
  assert.equal(api.aborted, true)
})

test('a pipe stuck in backpressure ends on cancel with reason identity and exact upstream cancel', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  let upstreamRef
  let cancels = 0
  let cancelReason
  const pulling = deferred()
  app.get('/pipe', (c) =>
    stream(c, async (st) => {
      api = st
      const upstream = new ReadableStream({
        pull(controller) {
          controller.enqueue(bytes('chunk'))
          pulling.resolve()
        },
        cancel(reason) {
          cancels++
          cancelReason = reason
        },
      })
      upstreamRef = upstream
      await st.pipe(upstream)
    })
  )
  const response = await app.fetch(new Request('http://example.test/pipe'))
  await pulling.promise
  assert.equal(api.aborted, false)

  const reason = { tag: 'pipe-cancel' }
  await response.body.cancel(reason)

  assert.equal(cancels, 1, 'upstream cancel is invoked exactly once')
  assert.equal(cancelReason, reason, 'upstream cancel receives the first reason by identity')
  assert.equal(upstreamRef.locked, false, 'upstream reader lock is released')
  assert.equal(api.aborted, true)
  assert.equal(api.closed, false)
  assert.equal(api.abortReason, reason)
})

test('pipe cancellation rejects with the first reason even when an upstream error races it', { timeout: 5000 }, async () => {
  const { readable, writable } = new TransformStream()
  const api = new StreamingApi(writable, readable)
  const reason = { tag: 'raced-reason' }
  const pulled = deferred()
  const upstream = new ReadableStream({
    pull(controller) {
      controller.enqueue(bytes('x'))
      pulled.resolve()
    },
  })
  let rejection
  const piping = api.pipe(upstream).catch((error) => {
    rejection = error
  })
  await pulled.promise
  await api.abort(reason)
  await piping
  assert.equal(rejection, reason, 'pipe rejects with the cancellation reason, not a stream error')
  assert.equal(upstream.locked, false)
  assert.equal(writable.locked, false, 'the pipe destination lock is released after settling')
})

test('a normal upstream pipe error keeps its error and the stream stays writable', { timeout: 5000 }, async () => {
  const app = new Hono()
  const sentinel = new Error('upstream broke')
  app.get('/recover', (c) =>
    stream(c, async (st) => {
      try {
        await st.pipe(new ReadableStream({ start(controller) { controller.error(sentinel) } }))
      } catch (error) {
        assert.equal(error, sentinel, 'the original upstream error is preserved')
      }
      assert.equal(st.aborted, false)
      await st.write('recovered')
    })
  )
  const response = await app.fetch(new Request('http://example.test/recover'))
  assert.equal(await readAll(response.body), 'recovered')
})

test('cleanups registered while abort cleanup is still running join the wait and run once', { timeout: 5000 }, async () => {
  const { readable, writable } = new TransformStream()
  const api = new StreamingApi(writable, readable)
  const order = []
  let resolveSlow
  api.onAbort(() => order.push('first'))
  api.onAbort(async () => {
    order.push('slow-start')
    await new Promise((resolve) => {
      resolveSlow = resolve
    })
    order.push('slow-end')
  })

  const abortPromise = api.abort({ tag: 'cleanup-race' })
  let abortSettled = false
  abortPromise.then(() => {
    abortSettled = true
  })
  await Promise.resolve()
  assert.equal(abortSettled, false)

  let lateRan = 0
  const lateSubscription = api.onAbort(() => {
    lateRan++
    order.push('late')
  })
  resolveSlow()
  await abortPromise
  assert.equal(abortSettled, true, 'the abort wait includes the late-registered cleanup')
  assert.deepEqual(order, ['first', 'slow-start', 'late', 'slow-end'])
  assert.equal(lateRan, 1)
  await lateSubscription

  // After settlement a new subscription still runs once with the original reason.
  let postReason
  const postSubscription = api.onAbort((reason) => {
    postReason = reason
  })
  await postSubscription
  assert.equal(postReason, api.abortReason)
  assert.equal(api.abort(), abortPromise, 'the completed abort promise is never reopened')
})

test('cleanup throws and async rejections isolate cleanly and never reject the abort promise', { timeout: 5000 }, async () => {
  const { readable, writable } = new TransformStream()
  const api = new StreamingApi(writable, readable)
  const ran = []
  api.onAbort(() => {
    ran.push('sync-throw')
    throw new Error('sync cleanup failure')
  })
  api.onAbort(async () => {
    ran.push('async-reject')
    throw new Error('async cleanup failure')
  })
  api.onAbort(() => {
    ran.push('rejected-promise')
    return Promise.reject(new Error('rejected cleanup'))
  })
  api.onAbort(() => ran.push('healthy'))

  let fulfilled = false
  await api.abort({ tag: 'failing-cleanups' }).then(() => {
    fulfilled = true
  })
  assert.equal(fulfilled, true, 'abort promise fulfills despite failing cleanups')
  assert.deepEqual(ran, ['sync-throw', 'async-reject', 'rejected-promise', 'healthy'])
  await new Promise((resolve) => setTimeout(resolve, 20))
  assert.equal(unhandled, 0, 'no unhandled rejection escapes from cleanup failures')
})

test('onAbort subscription promises wait for cancellation and do not block a normal close', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  let ran = 0
  const pendingSubscriptions = []
  app.get('/c', (c) =>
    stream(c, async (st) => {
      api = st
      pendingSubscriptions.push(st.onAbort(() => ran++))
      pendingSubscriptions.push(st.onAbort(() => ran++))
      await st.write('data')
    })
  )
  const response = await app.fetch(new Request('http://example.test/c'))
  assert.equal(await readAll(response.body), 'data')
  await Promise.all(pendingSubscriptions)
  assert.equal(api.closed, true)
  assert.equal(api.aborted, false)
  assert.equal(ran, 0, 'registered handlers do not run on normal close')

  const afterClose = api.onAbort(() => ran++)
  await afterClose
  assert.equal(ran, 0, 'handlers registered after close never run')
})

test('after normal close, every later cancellation source is a no-op and cleanups stay untouched', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  let cleanups = 0
  const controller = new AbortController()
  app.get('/done', (c) =>
    stream(c, async (st) => {
      api = st
      st.onAbort(() => cleanups++)
      await st.write('finished')
    })
  )
  const response = await app.fetch(
    new Request('http://example.test/done', { signal: controller.signal })
  )
  assert.equal(await readAll(response.body), 'finished')
  assert.equal(api.closed, true)
  assert.equal(api.aborted, false)

  await api.abort({ tag: 'late-explicit' })
  controller.abort({ tag: 'late-signal' })
  await response.body.cancel({ tag: 'late-body' })

  assert.equal(api.closed, true)
  assert.equal(api.aborted, false, 'the closed terminal state is not flipped')
  assert.equal(api.abortReason, undefined)
  assert.equal(cleanups, 0, 'no cleanup runs after normal close')
})

test('cancellation never invokes business onError nor emits an SSE error event', { timeout: 5000 }, async () => {
  const app = new Hono()
  let api
  let onErrorCalls = 0
  const gate = deferred()
  app.get('/sse-err', (c) =>
    streamSSE(
      c,
      async (st) => {
        api = st
        await st.writeSSE({ event: 'tick', data: 'hello\nworld' })
        await gate.promise
        throw new Error('business failure after cancel')
      },
      () => {
        onErrorCalls++
      }
    )
  )
  const response = await app.fetch(new Request('http://example.test/sse-err'))
  const reader = response.body.getReader()
  const first = await reader.read()
  assert.equal(
    new TextDecoder().decode(first.value),
    'event: tick\ndata: hello\ndata: world\n\n',
    'multi-line SSE data is preserved before cancellation'
  )

  await reader.cancel({ tag: 'sse-cancel' })
  gate.resolve()
  await new Promise((resolve) => setTimeout(resolve, 20))

  assert.equal(onErrorCalls, 0)
  assert.equal(api.aborted, true)
  const next = await reader.read()
  assert.equal(next.done, true, 'no SSE error event is sent after cancellation')
  reader.releaseLock()
})

test('ordinary stream, text headers and SSE framing keep their existing behavior through real routes', { timeout: 5000 }, async () => {
  const app = new Hono()
  app.get('/plain', (c) =>
    streamText(c, async (st) => {
      await st.write('alpha\n')
      await st.pipe(
        new ReadableStream({
          start(controller) {
            controller.enqueue(bytes('beta\n'))
            controller.close()
          },
        })
      )
      await st.writeln('omega')
    })
  )
  app.get('/events', (c) =>
    streamSSE(c, async (st) => {
      await st.writeSSE({ data: 'hello' })
      await st.writeSSE({ data: 'world' })
    })
  )

  const plain = await app.fetch(new Request('http://example.test/plain'))
  assert.match(plain.headers.get('content-type'), /^text\/plain/)
  assert.equal(await readAll(plain.body), 'alpha\nbeta\nomega\n')

  const events = await app.fetch(new Request('http://example.test/events'))
  assert.equal(events.headers.get('content-type'), 'text/event-stream')
  assert.equal(await readAll(events.body), 'data: hello\n\ndata: world\n\n')
})

test('the abort terminal state keeps later close idempotent and releases every internal lock', { timeout: 5000 }, async () => {
  const { readable, writable } = new TransformStream()
  const api = new StreamingApi(writable, readable)
  const reader = api.responseReadable.getReader()
  await api.write('prefix')
  await api.abort({ tag: 'locks' })
  await api.close() // idempotent after abort
  assert.equal(api.aborted, true)
  assert.equal(api.closed, false, 'close does not claim the closed terminal state after abort')
  assert.equal(readable.locked, false, 'internal reader lock released')
  assert.equal(writable.locked, false, 'internal writer lock released')
  await reader.cancel().catch(() => {})
  reader.releaseLock()
  assert.equal(api.responseReadable.locked, false)
})

test('aborting while a consumer read is in flight settles the read with the reason and never rejects the abort promise', { timeout: 5000 }, async () => {
  for (const mode of ['signal', 'explicit', 'body-cancel']) {
    const app = new Hono()
    let api
    const ready = deferred()
    app.get('/race', (c) =>
      stream(c, async (st) => {
        api = st
        ready.resolve()
        await new Promise(() => {})
      })
    )
    const controller = new AbortController()
    const response = await app.fetch(
      new Request('http://example.test/race', { signal: controller.signal })
    )
    await ready.promise
    const reader = response.body.getReader()
    // A pending read with no chunk queued: the internal pull is awaiting the
    // transform reader when cancellation arrives.
    const pendingRead = reader.read()
    await new Promise((resolve) => setTimeout(resolve, 1))

    const reason = { tag: 'in-flight-' + mode }
    if (mode === 'signal') {
      controller.abort(reason)
      await assert.rejects(pendingRead, (error) => error === reason)
    } else if (mode === 'explicit') {
      const aborting = api.abort(reason)
      await assert.rejects(pendingRead, (error) => error === reason)
      await aborting
    } else {
      await reader.cancel(reason)
      assert.equal((await pendingRead).done, true)
    }

    await api.abort()
    assert.equal(api.aborted, true)
    assert.equal(api.abortReason, reason)
    reader.releaseLock()
  }
  assert.equal(unhandled, 0, 'the in-flight pull never produces an unhandled rejection')
})
