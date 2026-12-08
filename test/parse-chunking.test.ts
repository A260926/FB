import {expect, test} from 'vitest'

import {createParser} from '../src/parse.ts'
import type {EventSourceMessage} from '../src/types.ts'

interface RecordedLog {
  events: EventSourceMessage[]
  comments: string[]
  retries: number[]
  errors: Array<{type: string; message: string}>
}

function record(chunks: string[], consumeReset = true): RecordedLog {
  const log: RecordedLog = {events: [], comments: [], retries: [], errors: []}
  const parser = createParser({
    onEvent: (event) => log.events.push({...event}),
    onComment: (comment) => log.comments.push(comment),
    onRetry: (retry) => log.retries.push(retry),
    onError: (error) => log.errors.push({type: error.type, message: error.message}),
  })

  for (const chunk of chunks) {
    parser.feed(chunk)
  }
  if (consumeReset) {
    parser.reset({consume: true})
  }
  return log
}

function rng(seed: number) {
  let state = seed >>> 0
  return () => {
    state = (state * 1664525 + 1013904223) >>> 0
    return state / 0x100000000
  }
}

function randomChunks(body: string, min: number, max: number, seed: number): string[] {
  const rand = rng(seed)
  const chunks: string[] = []
  let pos = 0
  while (pos < body.length) {
    // Never emit a zero-length cut here; empty chunks are covered separately.
    const size = Math.max(1, min + Math.floor(rand() * (max - min + 1)))
    chunks.push(body.slice(pos, pos + size))
    pos += size
  }
  return chunks
}

function fixedChunks(body: string, size: number): string[] {
  const chunks: string[] = []
  for (let pos = 0; pos < body.length; pos += size) {
    chunks.push(body.slice(pos, pos + size))
  }
  return chunks
}

/** Each line terminator becomes its own chunk; empty line-content chunks are kept. */
function terminatorChunks(body: string): string[] {
  const chunks: string[] = []
  let start = 0
  for (let i = 0; i < body.length; i++) {
    const code = body.charCodeAt(i)
    if (code === 10 || code === 13) {
      chunks.push(body.slice(start, i))
      chunks.push(body.slice(i, i + 1))
      start = i + 1
    }
  }
  chunks.push(body.slice(start))
  return chunks
}

function emptyInterleavedChunks(body: string): string[] {
  const rand = rng(99)
  const chunks: string[] = ['']
  for (const char of Array.from(body)) {
    chunks.push(char)
    if (rand() < 0.3) {
      chunks.push('')
    }
  }
  chunks.push('')
  return chunks
}

const BOM_LATIN1 = String.fromCharCode(0xef, 0xbb, 0xbf)
const BOM_CHAR = '﻿' // U+FEFF (decoded UTF-8 BOM as a single code unit)

const ISSUE_17 = ['data: A\r\n', 'data: B\r', '\n', 'data: C\r\n', '\n'].join('')

const CORPUS: Array<[string, string]> = [
  ['lf-basic', 'data: hello\n\n'],
  ['cr-basic', 'data: hello\r\r'],
  ['crlf-basic', 'data: hello\r\n\r\n'],
  ['mixed-endings', 'data: a\ndata: b\rdata: c\r\ndata: d\n\n'],
  ['crlf-split-across-feeds', ISSUE_17],
  ['issue-17-sequence', ISSUE_17],
  // The U+FEFF BOM code unit is ordinary stream text to the parser (the
  // leading-BOM strip keys on the three code units U+00EF/U+00BB/U+00BF and
  // only applies to the very first feed chunk), so it is chunking-invariant.
  ['bom-char', `${BOM_CHAR}data: bomful 1\n\n`],
  ['id-with-nul', 'id: abc\0def\ndata: x\n\n'],
  ['retry-valid-and-invalid', 'retry: 1500\nretry: 2000x\n\n'],
  ['unknown-field', 'foobar: something\njust text without colon\n\n'],
  ['comments-multibyte', ': 第二 ♥ ❤️\n: keep-alive\n'],
  ['multiline-data', 'data: line one\ndata: line two\ndata: line three\n\n'],
  ['empty-data-line', 'data:\n\ndata\ndata\n\ndata: test\n\n'],
  ['long-single-lf-line', `data: ${'x'.repeat(20_000)}\n\n`],
  ['long-single-cr-line', `data: ${'y'.repeat(20_000)}\r\r`],
  ['long-comment', `:${'c'.repeat(10_000)}\n`],
  [
    'cr-recording',
    Array.from({length: 500}, (_, i) => `id: ${i}\revent: tick\rdata: payload ${i}\r\r`).join(''),
  ],
  [
    'mixed-recording',
    Array.from({length: 500}, (_, i) => {
      const eol = ['\n', '\r', '\r\n'][i % 3]
      return `id: ${i}${eol}event: delta${eol}data: {"i":${i}}${eol}${eol}`
    }).join(''),
  ],
  ['unterminated-tail', 'data: partial event payload'],
  ['only-terminators', '\r\n\n\r\r\n'],
]

const CHUNKERS: Array<[string, (body: string) => string[]]> = [
  ['whole', (body) => [body]],
  ['code-unit-1', (body) => body.split('')],
  ['code-point-1', (body) => Array.from(body)],
  ['fixed-1', (body) => fixedChunks(body, 1)],
  ['fixed-3', (body) => fixedChunks(body, 3)],
  ['fixed-7', (body) => fixedChunks(body, 7)],
  ['fixed-64', (body) => fixedChunks(body, 64)],
  ['fixed-256', (body) => fixedChunks(body, 256)],
  ['fixed-4096', (body) => fixedChunks(body, 4096)],
  ['random-1-4096', (body) => randomChunks(body, 1, 4096, 7)],
  ['random-256-1024', (body) => randomChunks(body, 256, 1024, 11)],
  ['random-0-8', (body) => randomChunks(body, 0, 8, 456)],
  ['random-0-64', (body) => randomChunks(body, 0, 64, 123)],
  ['terminator-split', terminatorChunks],
  ['empty-interleaved', emptyInterleavedChunks],
]

test.each(CORPUS)('chunking invariance: %s', (_name, body) => {
  const reference = record([body])
  for (const [chunkerName, chunker] of CHUNKERS) {
    const log = record(chunker(body))
    expect(log, `chunker ${chunkerName}`).toEqual(reference)
  }
})

test('the three-code-unit BOM prefix is stripped from the first feed chunk', () => {
  const log = record([`${BOM_LATIN1}data: bomful 1\n\n`])
  expect(log.events).toEqual([{id: undefined, event: undefined, data: 'bomful 1'}])
})

test('empty chunks between every character do not change the result', () => {
  const body = 'data: hello\r\ndata: world\n\n: comment\r'
  const reference = record([body])
  const chunks: string[] = []
  for (const char of body.split('')) {
    chunks.push('', char, '')
  }
  expect(record(chunks)).toEqual(reference)
})

test('reset({consume: false}) discards an unterminated line without callbacks', () => {
  const log = record(['{"error":"boom"}'], false)
  expect(log.events).toHaveLength(0)
  expect(log.errors).toHaveLength(0)
  expect(log.comments).toHaveLength(0)
})

test('a multi-megabyte single data line survives tiny chunks exactly', () => {
  const blob = 'a'.repeat(2 * 1024 * 1024)
  const body = `event: tool_call\ndata: {"name":"write_file","arguments":"${blob}"}\n\n`
  const chunks = randomChunks(body, 256, 1024, 11)
  const log = record(chunks)

  expect(log.events).toHaveLength(1)
  expect(log.events[0]!.event).toBe('tool_call')
  const expectedData = `{"name":"write_file","arguments":"${blob}"}`
  expect(log.events[0]!.data).toBe(expectedData)
  expect(log.events[0]!.data.length).toBe(expectedData.length)
})

test('a CR split across chunks as CRLF does not split events (issue #17)', () => {
  // Feed the exact chunk boundaries from the regression report.
  const exact = record(['data: A\r\n', 'data: B\r', '\n', 'data: C\r\n', '\n'])
  expect(exact.events).toHaveLength(1)
  expect(exact.events[0]!.data).toBe('A\nB\nC')

  // The same stream delivered one code unit at a time must agree.
  const charByChar = record(ISSUE_17.split(''))
  expect(charByChar.events).toEqual(exact.events)
})
