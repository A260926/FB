import {expect, test} from 'vitest'

import {createParser} from '../src/parse.ts'
import type {ParserCallbacks, ParserConfig} from '../src/types.ts'

/**
 * Differential fuzz: the same stream must produce the exact same trace of the
 * four content callbacks (onEvent, onId, onComment, onRetry) — kinds, contents
 * and ordering — whether fed as one chunk or partitioned at arbitrary character
 * boundaries: char-by-char, with empty chunks, and with cuts landing on/around
 * every CR and LF. This is the property a re-packeting security gateway breaks
 * when a parser folds CR/CRLF per chunk.
 *
 * `onError` is intentionally excluded from the equality check: lines discarded
 * *before completion* (an invalid field name that only becomes known across a
 * feed boundary) are spec-permitted to skip `onError`, so the error trace can
 * depend on chunking even though the content trace does not. That behavior is
 * documented on `ParserCallbacks.onError` and covered in `parse.test.ts`.
 */

type ContentCall =
  | ['id', string]
  | ['event', string | undefined, string | undefined, string]
  | ['comment', string]
  | ['retry', number]

function recorder() {
  const calls: ContentCall[] = []
  const callbacks: ParserCallbacks = {
    onId: (id) => calls.push(['id', id]),
    onEvent: (event) => calls.push(['event', event.id, event.event, event.data]),
    onComment: (comment) => calls.push(['comment', comment]),
    onRetry: (retry) => calls.push(['retry', retry]),
    // Swallow errors; they are asserted separately from the content trace.
    onError: () => {},
  }
  return {calls, callbacks}
}

function feedAll(chunks: string[], config: ParserConfig = {}): ContentCall[] {
  const {calls, callbacks} = recorder()
  const parser = createParser({...callbacks, ...config})
  for (const chunk of chunks) {
    parser.feed(chunk)
  }
  return calls
}

// Deterministic PRNG so the fuzz is reproducible across runs/CI.
function makeRng(seed: number): () => number {
  let a = seed >>> 0 || 1
  return () => {
    a = (a + 0x6d2b79f5) >>> 0
    let t = a
    t = Math.imul(t ^ (t >>> 15), t | 1)
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61)
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296
  }
}

const WORD_CHARS = 'abcdefghijklmnopqrstuvwxyz0123456789 -_é中文字😀♥🎉'
function word(rng: () => number, maxLen = 24): string {
  const len = 1 + Math.floor(rng() * maxLen)
  let out = ''
  for (let i = 0; i < len; i++) {
    out += WORD_CHARS[Math.floor(rng() * WORD_CHARS.length)]!
  }
  return out
}

type EndingMode = 'lf' | 'crlf' | 'cr' | 'mixed'
const ENDING_MODES: EndingMode[] = ['lf', 'crlf', 'cr', 'mixed']

function terminator(mode: EndingMode, rng: () => number): string {
  if (mode === 'lf') return '\n'
  if (mode === 'crlf') return '\r\n'
  if (mode === 'cr') return '\r'
  return (['\n', '\r\n', '\r'] as const)[Math.floor(rng() * 3)]!
}

function randomLine(rng: () => number, seq: number): string {
  const kind = Math.floor(rng() * 15)
  switch (kind) {
    case 0:
      return `data: ${word(rng)}`
    case 1:
      return `data:${word(rng)}`
    case 2:
      return 'data: '
    case 3:
      return 'data'
    case 4:
      return `event: ${(['delta', 'usage', 'tick', 'done'] as const)[seq % 4]}`
    case 5:
      return 'event:'
    case 6:
      return `id: ${seq}`
    case 7:
      return 'id:'
    case 8:
      return 'id: bad\0id'
    case 9:
      return `retry: ${(['1000', '50', '50x', '0'] as const)[seq % 4]}`
    case 10:
      return 'retry:'
    case 11:
      return `: ${word(rng)}`
    case 12:
      return `:${word(rng)}`
    case 13:
      return `foobar: ${word(rng)}`
    default:
      return word(rng)
  }
}

function randomStream(rng: () => number, mode: EndingMode): string {
  const lineCount = 1 + Math.floor(rng() * 26)
  let stream = ''
  for (let i = 0; i < lineCount; i++) {
    // ~1 in 8 lines is blank (a bare terminator), exercising event dispatch.
    stream += rng() < 0.12 ? '' : randomLine(rng, i)
    if (i < lineCount - 1 || rng() < 0.85) {
      stream += terminator(mode, rng)
    }
  }
  if (rng() < 0.2) {
    stream = (rng() < 0.5 ? '\uFEFF' : '\xEF\xBB\xBF') + stream
  }
  return stream
}

// Every way to cut a stream into chunks that the requirements call out.
function allChunkings(stream: string, rng: () => number): string[][] {
  const out: string[][] = []

  // Fixed-width slices, size 1..8 — size 1 is the strict char-by-char feed.
  for (let size = 1; size <= 8; size++) {
    const chunks: string[] = []
    for (let pos = 0; pos < stream.length; pos += size) {
      chunks.push(stream.slice(pos, pos + size))
    }
    out.push(chunks)
  }

  // Every single two-way cut, so each character boundary is a feed boundary once.
  for (let cut = 1; cut < stream.length; cut++) {
    out.push([stream.slice(0, cut), stream.slice(cut)])
  }

  // Cuts immediately before and after every CR and LF, so split terminators
  // (including `\r` and `\n` landing in separate chunks) are all exercised.
  for (let i = 0; i < stream.length; i++) {
    const code = stream.charCodeAt(i)
    if (code === 10 || code === 13) {
      if (i > 0) out.push([stream.slice(0, i), stream.slice(i)])
      if (i + 1 < stream.length) out.push([stream.slice(0, i + 1), stream.slice(i + 1)])
    }
  }

  // Random variable-size partitions with empty strings interspersed.
  for (let trial = 0; trial < 12; trial++) {
    const chunks: string[] = []
    let pos = 0
    while (pos < stream.length) {
      if (rng() < 0.2) chunks.push('')
      const size = 1 + Math.floor(rng() * 12)
      chunks.push(stream.slice(pos, pos + size))
      pos += size
    }
    chunks.push('')
    out.push(chunks)
  }

  return out
}

test('content callbacks are chunk-independent for every ending mode and cut', () => {
  const rng = makeRng(0x535345)
  let streams = 0

  for (const mode of ENDING_MODES) {
    for (let i = 0; i < 10; i++) {
      const stream = randomStream(rng, mode)
      const reference = feedAll([stream])
      for (const chunks of allChunkings(stream, rng)) {
        expect(feedAll(chunks), `mode=${mode} stream=${streams} chunks=${chunks.length}`).toEqual(
          reference,
        )
      }
      streams++
    }
  }

  expect(streams).toBe(40)
})

test('all-CR and all-CRLF streams survive every cut width including split terminators', () => {
  const rng = makeRng(0x43524c46)
  for (const mode of ['cr', 'crlf'] as const) {
    const stream = randomStream(rng, mode)
    expect(stream).toContain(mode === 'cr' ? '\r' : '\r\n')
    const reference = feedAll([stream])

    for (let size = 1; size <= stream.length; size++) {
      const chunks: string[] = []
      for (let pos = 0; pos < stream.length; pos += size) {
        chunks.push(stream.slice(pos, pos + size))
      }
      expect(feedAll(chunks), `${mode} cut width ${size}`).toEqual(reference)
    }
  }
})

test('a gateway-style CRLF stream with id/event/multi-line data is cut-independent', () => {
  const rng = makeRng(7)
  let stream = ''
  for (let i = 0; i < 60; i++) {
    stream += `id: ${i}\r\nevent: ${rng() < 0.8 ? 'delta' : 'usage'}\r\n`
    const lines = 1 + Math.floor(rng() * 3)
    for (let k = 0; k < lines; k++) {
      stream += `data: ${JSON.stringify({seq: i, part: k, text: word(rng, 30)})}\r\n`
    }
    stream += '\r\n'
  }

  const reference = feedAll([stream])
  for (const chunks of allChunkings(stream, rng)) {
    expect(feedAll(chunks)).toEqual(reference)
  }
  // The reference itself must contain onId-then-onEvent ordering and multi-line data.
  expect(reference[0]?.[0]).toBe('id')
  expect(reference.some((call) => call[0] === 'event' && call[3].includes('\n'))).toBe(true)
})

test('content callbacks stay chunk-independent under a maxBufferSize the stream never exceeds', () => {
  const rng = makeRng(0x627566)
  for (const mode of ENDING_MODES) {
    // Short streams and a generous limit: no overflow can occur, so the limit
    // must be invisible to every chunking.
    const stream = randomStream(rng, mode).slice(0, 48)
    const reference = feedAll([stream], {maxBufferSize: 4096})
    for (const chunks of allChunkings(stream, rng)) {
      expect(feedAll(chunks, {maxBufferSize: 4096}), mode).toEqual(reference)
    }
  }
})

test('a maxBufferSize overflow terminates the parser regardless of how input is chunked', () => {
  // Accumulating multi-line data (no blank line to dispatch it) overflows the
  // buffer through `data.length`, on every terminator form. A single-line event
  // that dispatches immediately is exempt by design (it never buffers).
  for (const ending of ['\n', '\r\n', '\r'] as const) {
    const whole = Array.from({length: 24}, (_, i) => `data: chunk-${i}${ending}`).join('')

    // Whole-stream feed: the overflowing feed reports via onError and returns;
    // the *next* feed throws.
    const parserWhole = createParser({maxBufferSize: 16, onError: () => {}})
    parserWhole.feed(whole)
    expect(() => parserWhole.feed('data: z\n\n')).toThrow(/max buffer size/)

    // One character at a time: the feed that detects overflow likewise returns,
    // and some later char-feed throws — the end state must be the same (terminated).
    const parserDrip = createParser({maxBufferSize: 16, onError: () => {}})
    let dripTerminated = false
    for (const char of whole) {
      try {
        parserDrip.feed(char)
      } catch (error) {
        expect((error as Error).message).toMatch(/max buffer size/)
        dripTerminated = true
        break
      }
    }
    if (!dripTerminated) {
      expect(() => parserDrip.feed('data: z\n\n')).toThrow(/max buffer size/)
    }

    // After reset both parsers work again.
    parserWhole.reset()
    parserWhole.feed('data: ok\n\n')
    parserDrip.reset()
    parserDrip.feed('data: ok\n\n')
    expect(feedAll(['data: ok\n\n'])).toEqual([['event', undefined, undefined, 'ok']])
  }
})

test('reset() leaves identical content state regardless of how discarded input was chunked', () => {
  const rng = makeRng(0x726573)
  const junk = JSON.stringify({error: 'Internal Server Error', message: word(rng, 40)})

  for (const consume of [false, true]) {
    const reference = (() => {
      const {calls, callbacks} = recorder()
      const parser = createParser(callbacks)
      parser.feed(junk)
      parser.reset({consume})
      parser.feed('data: after\n\n')
      return calls
    })()

    for (let cut = 1; cut < junk.length; cut += 7) {
      const {calls, callbacks} = recorder()
      const parser = createParser(callbacks)
      parser.feed(junk.slice(0, cut))
      parser.feed('')
      parser.feed(junk.slice(cut))
      parser.reset({consume})
      parser.feed('data: after\n\n')
      expect(calls, `consume=${consume} cut=${cut}`).toEqual(reference)
    }
  }
})

test('pending CR is cleared by reset and cannot fire a phantom blank line afterwards', () => {
  const {calls, callbacks} = recorder()
  const parser = createParser(callbacks)
  parser.feed('data: one\r')
  parser.reset()
  parser.feed('\ndata: two\n\n')
  expect(calls).toEqual([['event', undefined, undefined, 'two']])
})

test('a split CRLF never dispatches an event early or loses the event type', () => {
  // The exact gateway failure shape: a multi-line event whose CRLF pairs are
  // split across feeds at different points. Whole-feed and char-feed must agree.
  const stream = 'id: 9\r\nevent: delta\r\ndata: part0\r\ndata: part1\r\n\r\n'
  const whole = feedAll([stream])
  const drip = feedAll(stream.split(''))
  expect(drip).toEqual(whole)
  expect(whole).toEqual([
    ['id', '9'],
    ['event', '9', 'delta', 'part0\npart1'],
  ])
})
