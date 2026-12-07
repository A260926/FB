// End-to-end cancellation demo for the Hono streaming lifecycle.
//
// Run after building (node task_support/run.mjs target):
//   node examples/cancel-stream.mjs
//
// The route emits one segment, then pipes an upstream ReadableStream. The
// client reads that first segment, then aborts the request with an object
// reason. The same reason reaches the upstream cancel and every cleanup, and
// the abort promise resolves only once all cleanup has finished.

import { Hono } from '../.task-build/src/hono.mjs'
import { stream } from '../.task-build/src/helper/streaming/index.mjs'

const encoder = new TextEncoder()
const decode = (value) => new TextDecoder().decode(value)

let api
const cleanupOrder = []
let upstreamCancelReason
let resolveSlowCleanup

// An upstream that hands out one chunk and then idles; its cancel hook is how
// we observe the reason propagated through pipe().
const upstream = new ReadableStream({
  pull(controller) {
    controller.enqueue(encoder.encode('beta\n'))
    // Keep the source open so a second pull waits until cancellation.
    return new Promise(() => {})
  },
  cancel(reason) {
    upstreamCancelReason = reason
  },
})

const app = new Hono()
app.get('/feed', (c) =>
  stream(c, async (current) => {
    api = current

    current.onAbort((reason) => {
      cleanupOrder.push('release-db-connection')
      return reason
    })
    current.onAbort(async (reason) => {
      cleanupOrder.push('flush-metrics')
      // Simulate an asynchronous cleanup that must be awaited.
      await new Promise((resolve) => {
        resolveSlowCleanup = resolve
      })
      cleanupOrder.push('metrics-flushed')
      return reason
    })

    await current.write('alpha\n')
    try {
      await current.pipe(upstream)
    } catch (error) {
      // After cancellation pipe() rejects with the first reason; the stream is
      // already torn down, so the business callback just winds up here.
      cleanupOrder.push('pipe-stopped:' + (error && error.type))
    }
  })
)

const run = async () => {
  const controller = new AbortController()
  const response = await app.fetch(
    new Request('http://example.test/feed', { signal: controller.signal })
  )
  const reader = response.body.getReader()

  // 1. Consume one segment while the rest of the stream stays open.
  const first = await reader.read()
  console.log('read first segment   :', JSON.stringify(decode(first.value)))

  // 2. Abort the request with an explicit object reason.
  const reason = { type: 'client-navigated-away', requestId: 'req_123' }
  controller.abort(reason)

  // The body now surfaces the same reason to a pending read.
  try {
    await reader.read()
  } catch (error) {
    console.log('body read rejected    : reason identity =', error === reason)
  }

  // 3. The abort promise (shared by signal, body.cancel and explicit abort)
  //    resolves only after every cleanup, including the asynchronous one.
  //    Grab it first, then release the slow cleanup so the wait can finish.
  const abortSettled = api.abort()
  resolveSlowCleanup?.()
  await abortSettled

  console.log('upstream cancel reason: identity =', upstreamCancelReason === reason)
  console.log('cleanup order         :', cleanupOrder)
  console.log('final state           :', {
    aborted: api.aborted,
    closed: api.closed,
    abortReason: api.abortReason,
    sameReason: api.abortReason === reason,
  })
}

run()
