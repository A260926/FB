import test from 'node:test'
import assert from 'node:assert/strict'
import { Hono } from '../.task-build/src/hono.mjs'
import { StreamingApi } from '../.task-build/src/utils/stream.mjs'
import { stream, streamText, streamSSE } from '../.task-build/src/helper/streaming/index.mjs'

const deferred = () => {
  let resolve
  const promise = new Promise(r => { resolve = r })
  return { promise, resolve }
}
const bytes = s => new TextEncoder().encode(s)

test('real Hono ordinary, text and SSE responses preserve incremental bytes', { timeout: 3000 }, async () => {
  for (const [name, helper, sse] of [['raw', stream, false], ['text', streamText, false], ['sse', streamSSE, true]]) {
    const app = new Hono()
    const gate = deferred()
    const started = deferred()
    let api, aborts = 0
    app.get('/feed', c => helper(c, async current => {
      api = current
      current.onAbort(() => { aborts++ })
      if (sse) await current.writeSSE({ event: 'tick', data: 'hello\r\nworld', id: 'e1', retry: 10 })
      else await current.write('alpha\n')
      started.resolve()
      await gate.promise
      if (sse) await current.writeSSE({ data: 'omega' })
      else {
        await current.pipe(new ReadableStream({ start(c) { c.enqueue(bytes('beta\n')); c.close() } }))
        await current.writeln('omega')
      }
    }))
    const response = await app.fetch(new Request('http://example.test/feed'))
    assert.equal(response.status, 200)
    const reader = response.body.getReader()
    const first = await reader.read()
    assert.equal(new TextDecoder().decode(first.value), sse ? 'event: tick\ndata: hello\ndata: world\nid: e1\nretry: 10\n\n' : 'alpha\n')
    await started.promise
    assert.equal(api.closed, false)
    gate.resolve()
    let tail = ''
    for (;;) { const next = await reader.read(); if (next.done) break; tail += new TextDecoder().decode(next.value) }
    reader.releaseLock()
    assert.equal(tail, sse ? 'data: omega\n\n' : 'beta\nomega\n')
    assert.equal(api.closed, true)
    assert.equal(aborts, 0)
    if (name === 'text') assert.match(response.headers.get('content-type'), /^text\/plain/)
    if (sse) assert.equal(response.headers.get('content-type'), 'text/event-stream')
    console.log(`EXISTING_HTTP_STREAM_ASSERT helper=${name} prefix-before-release=true normal-aborts=0`)
  }
})

test('real StreamingApi recovers writer ownership after a failed pipe', { timeout: 3000 }, async () => {
  const { readable, writable } = new TransformStream()
  const api = new StreamingApi(writable, readable)
  const reader = api.responseReadable.getReader()
  const sentinel = new Error('upstream broke')
  await assert.rejects(api.pipe(new ReadableStream({ start(c) { c.error(sentinel) } })), e => e === sentinel)
  const write = api.write('after pipe')
  assert.equal(new TextDecoder().decode((await reader.read()).value), 'after pipe')
  await write
  const close = api.close()
  assert.equal((await reader.read()).done, true)
  await close
  reader.releaseLock()
  console.log('EXISTING_PIPE_RECOVERY_ASSERT same-error=true subsequent-write=true')
})

test('response cancellation actually calls the upstream source cancel hook', { timeout: 3000 }, async () => {
  const signal = deferred()
  const upstream = new ReadableStream({ cancel() { signal.resolve() } })
  const writable = new WritableStream()
  const api = new StreamingApi(writable, upstream)
  let callbacks = 0
  api.onAbort(() => { callbacks++ })
  await api.responseReadable.cancel('reader stopped')
  await signal.promise
  assert.equal(api.aborted, true)
  assert.equal(callbacks, 1)
  console.log('EXISTING_CANCEL_SOURCE_ASSERT aborted=true subscriber-count=1')
})

test('response cancellation settles a write held by TransformStream backpressure', { timeout: 3000 }, async () => {
  const { readable, writable } = new TransformStream()
  const api = new StreamingApi(writable, readable)
  await api.write('queued prefix')
  let settled = false
  const write = api.write('blocked suffix').then(() => { settled = true })
  await Promise.resolve()
  assert.equal(settled, false)
  await api.responseReadable.cancel({ operation: 'consumer stopped' })
  await write
  assert.equal(api.aborted, true)
  console.log('EXISTING_BACKPRESSURE_CANCEL_ASSERT pending-before=true settled-after=true')
})

test('response cancellation reaches a piped source and releases its pipe lock', { timeout: 3000 }, async () => {
  const { readable, writable } = new TransformStream()
  const api = new StreamingApi(writable, readable)
  const pulled = deferred()
  let cancels = 0
  const upstream = new ReadableStream({
    pull(c) { c.enqueue(bytes('chunk')); pulled.resolve() },
    cancel() { cancels++ },
  })
  let rejected = false
  const piping = api.pipe(upstream).catch(() => { rejected = true })
  await pulled.promise
  await api.responseReadable.cancel({ operation: 'pipe stopped' })
  await piping
  assert.equal(rejected, true)
  assert.equal(cancels, 1)
  assert.equal(upstream.locked, false)
  console.log('EXISTING_PIPE_CANCEL_ASSERT upstream-cancel=1 upstream-unlocked=true')
})
