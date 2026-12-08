/**
 * Replays a captured-style SSE stream through `createParser().feed()` twice: once as a single
 * chunk and once re-chunked the way a buffering proxy delivers it, then reports whether the
 * two runs produced the same callbacks and how much heap the chunked run allocated.
 *
 * Run with:
 *   node bench/rechunk.ts [--seed N] [--events N]
 */

import {getHeapStatistics} from 'node:v8'

import {createParser} from '../src/parse.ts'

const args = process.argv.slice(2)
const argValue = (name: string, fallback: number) => {
  const i = args.indexOf(name)
  return i === -1 ? fallback : Number(args[i + 1])
}

let state = argValue('--seed', 7) >>> 0 || 7
const rand = () => {
  state ^= state << 13
  state >>>= 0
  state ^= state >>> 17
  state ^= state << 5
  state >>>= 0
  return state / 4294967296
}
const between = (lo: number, hi: number) => lo + Math.floor(rand() * (hi - lo + 1))
const letters = (n: number) => {
  let out = ''
  for (let i = 0; i < n; i++) out += String.fromCharCode(97 + between(0, 25))
  return out
}

// An upstream gateway that speaks CRLF, with typed, numbered events and multi-line payloads.
const eventCount = argValue('--events', 4000)
let stream = ''
for (let i = 0; i < eventCount; i++) {
  stream += `id: ${i}\r\nevent: ${rand() < 0.8 ? 'delta' : 'usage'}\r\n`
  const lines = between(1, 3)
  for (let k = 0; k < lines; k++) {
    stream += `data: ${JSON.stringify({seq: i, part: k, text: letters(between(4, 40))})}\r\n`
  }
  stream += '\r\n'
}

// The proxy flushes whenever its buffer reaches a random size.
const chunks: string[] = []
for (let pos = 0; pos < stream.length; ) {
  const size = between(32, 2048)
  chunks.push(stream.slice(pos, pos + size))
  pos += size
}

function replay(input: string[]) {
  const seen: string[] = []
  const parser = createParser({
    onEvent: (event) => seen.push(`${event.id}|${event.event}|${event.data}`),
    onId: (id) => seen.push(`id:${id}`),
  })
  for (const chunk of input) parser.feed(chunk)
  return seen
}

const whole = replay([stream])
const chunked = replay(chunks)

let firstMismatch = -1
for (let i = 0; i < Math.max(whole.length, chunked.length); i++) {
  if (whole[i] !== chunked[i]) {
    firstMismatch = i
    break
  }
}

// Heap allocated while feeding the chunked stream, per input character (median of 7 runs).
const sink = {count: 0}
const measure = () => {
  const parser = createParser({onEvent: () => sink.count++, onId: () => {}})
  const before = getHeapStatistics().total_allocated_bytes
  for (const chunk of chunks) parser.feed(chunk)
  return (getHeapStatistics().total_allocated_bytes - before) / stream.length
}
for (let i = 0; i < 4; i++) measure()
const samples = Array.from({length: 7}, measure).sort((a, b) => a - b)

console.log(`input: ${stream.length} chars, ${chunks.length} chunks, ${eventCount} events sent`)
console.log(`whole-stream callbacks:   ${whole.length}`)
console.log(`re-chunked callbacks:     ${chunked.length}`)
console.log(
  firstMismatch === -1
    ? 'callbacks identical'
    : `first divergence at callback #${firstMismatch}: whole=${JSON.stringify(whole[firstMismatch])} chunked=${JSON.stringify(chunked[firstMismatch])}`,
)
console.log(`heap allocated while parsing: ${samples[3].toFixed(2)} bytes per input char`)
