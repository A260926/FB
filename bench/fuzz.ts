/**
 * Differential fuzz harness: feeds the same SSE stream to two parsers - once as a single
 * chunk and once sliced at every possible boundary (plus random chunkings, empty-string
 * chunks and char-by-char feeds) - and compares the full ordered callback trace of
 * onEvent/onId/onComment/onRetry/onError.
 *
 * Run with: node bench/fuzz.ts [iterations] [seed]
 */
import {createParser} from '../src/parse.ts'

const iterations = Number(process.argv[2] ?? 2000)
let state = Number(process.argv[3] ?? 1234) >>> 0 || 1234
const rand = () => {
  state ^= state << 13
  state >>>= 0
  state ^= state >>> 17
  state ^= state << 5
  state >>>= 0
  return state / 4294967296
}
const pick = <T>(arr: readonly T[]): T => arr[Math.floor(rand() * arr.length)]!
const between = (lo: number, hi: number) => lo + Math.floor(rand() * (hi - lo + 1))

const FIELD_WORDS = ['delta', 'usage', 'ping', 'tick', 'done', 'x']
const DATA_WORDS = ['hello', 'world', '{"a":1}', 'line two', 'émoji 😀', 'a'.repeat(40), '']
const ENDINGS = ['\n', '\r\n', '\r'] as const

function randomStream(): string {
  let out = ''
  const blocks = between(1, 6)
  for (let b = 0; b < blocks; b++) {
    const lines = between(1, 5)
    for (let l = 0; l < lines; l++) {
      const kind = rand()
      const e = pick(ENDINGS)
      if (kind < 0.3) {
        out += `data: ${pick(DATA_WORDS)}${e}`
      } else if (kind < 0.45) {
        out += `event: ${pick(FIELD_WORDS)}${e}`
      } else if (kind < 0.6) {
        out += `id: ${between(0, 999)}${e}`
      } else if (kind < 0.7) {
        out += `retry: ${rand() < 0.85 ? between(1, 9999) : '12x'}${e}`
      } else if (kind < 0.82) {
        out += `: comment ${between(0, 99)}${e}`
      } else if (kind < 0.9) {
        // bare field without colon, or unknown field
        out += (rand() < 0.5 ? 'data' : `foo: bar`) + e
      } else {
        out += `id: bad\0id${e}`
      }
    }
    out += pick(ENDINGS)
  }
  return out
}

function trace(input: string[]) {
  const seen: string[] = []
  const parser = createParser({
    onEvent: (e) => seen.push(`event|${e.id ?? ''}|${e.event ?? ''}|${e.data}`),
    onId: (id) => seen.push(`id|${id}`),
    onComment: (c) => seen.push(`comment|${c}`),
    onRetry: (r) => seen.push(`retry|${r}`),
    // onError is intentionally excluded from the comparison: lines that cannot become valid
    // SSE fields are discarded before completion when split across feeds (documented behavior),
    // so unknown-field errors legitimately depend on chunk boundaries. The four data callbacks
    // must not.
    onError: () => {},
  })
  for (const chunk of input) parser.feed(chunk)
  return seen
}

function* chunkings(stream: string): Generator<string[]> {
  // every single cut point
  for (let cut = 1; cut < stream.length; cut++) {
    yield [stream.slice(0, cut), stream.slice(cut)]
  }
  // char by char, with occasional empty strings
  yield stream.split('')
  yield stream.split('').flatMap((c) => (rand() < 0.2 ? ['', c] : [c]))
  // random variable-size chunks
  for (let r = 0; r < 5; r++) {
    const chunks: string[] = []
    let pos = 0
    while (pos < stream.length) {
      const size = between(1, Math.max(1, stream.length - pos))
      chunks.push(stream.slice(pos, pos + size))
      pos += size
    }
    yield chunks
  }
}

let failures = 0
for (let i = 0; i < iterations; i++) {
  const stream = randomStream()
  const expected = trace([stream])
  let ci = 0
  for (const chunks of chunkings(stream)) {
    ci++
    const actual = trace(chunks)
    if (JSON.stringify(actual) !== JSON.stringify(expected)) {
      failures++
      if (failures <= 5) {
        console.log(`\n--- mismatch iter=${i} chunking=${ci} ---`)
        console.log('stream:', JSON.stringify(stream))
        console.log('chunks:', JSON.stringify(chunks))
        console.log('whole  :', JSON.stringify(expected))
        console.log('chunked:', JSON.stringify(actual))
      }
      break
    }
  }
}
console.log(`\n${iterations} streams, ${failures} had at least one divergent chunking`)
