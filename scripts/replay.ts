/**
 * Replays captured gateway streams through the parser, chunk by chunk, exactly as they
 * were received, and reports when each event came out.
 *
 *   node scripts/replay.ts                      # replay fixtures/gateway-capture.json
 *   node scripts/replay.ts --verbose            # also print every feed() call
 *   node scripts/replay.ts --stream             # same captures as raw bytes through EventSourceParserStream
 *   node scripts/replay.ts --bench              # throughput on a synthetic gateway dump
 *   node scripts/replay.ts --bench --mb 16 --chunk 65536
 */
import {readFileSync} from 'node:fs'
import {fileURLToPath} from 'node:url'

import {createParser} from '../src/parse.ts'
import {EventSourceParserStream} from '../src/stream.ts'
import type {EventSourceMessage} from '../src/types.ts'

const args = process.argv.slice(2)
const flag = (name: string) => args.includes(name)
const opt = (name: string, fallback: number) => {
  const i = args.indexOf(name)
  return i === -1 ? fallback : Number(args[i + 1])
}

const show = (s: string) => JSON.stringify(s.length > 48 ? `${s.slice(0, 45)}...` : s)

/**
 * Character offsets (exclusive end) at which an event becomes complete, i.e. the end of
 * the blank line that dispatches it. Kept deliberately small: only what the replay
 * report needs, not a second parser.
 */
function dispatchOffsets(text: string): number[] {
  const out: number[] = []
  let lineStart = 0
  let hasData = false
  let i = 0
  while (i < text.length) {
    const c = text.charCodeAt(i)
    if (c !== 10 && c !== 13) {
      i++
      continue
    }
    const line = text.slice(lineStart, i)
    i++
    if (line === '') {
      if (hasData) out.push(i)
      hasData = false
    } else if (line === 'data' || line.startsWith('data:')) {
      hasData = true
    }
    if (c === 13 && text.charCodeAt(i) === 10) i++
    lineStart = i
  }
  return out
}

function replay(name: string, chunks: string[]) {
  const got: Array<{feed: number; event: EventSourceMessage}> = []
  let current = 0
  const parser = createParser({onEvent: (event) => got.push({feed: current, event})})

  const whole: EventSourceMessage[] = []
  createParser({onEvent: (event) => whole.push(event)}).feed(chunks.join(''))

  const offsets = dispatchOffsets(chunks.join(''))
  const expectedFeed: number[] = []
  let end = 0
  let k = 0
  for (const [index, chunk] of chunks.entries()) {
    end += chunk.length
    while (k < offsets.length && offsets[k]! <= end) {
      expectedFeed.push(index)
      k++
    }
  }

  for (const [index, chunk] of chunks.entries()) {
    current = index
    const before = got.length
    parser.feed(chunk)
    if (flag('--verbose')) {
      console.log(`  feed #${index} ${show(chunk)} -> ${got.length - before} event(s)`)
    }
  }

  let late = 0
  for (const [i, {feed}] of got.entries()) {
    const want = expectedFeed[i]
    if (want !== undefined && feed > want) {
      late++
      if (late <= 5) {
        console.log(`  event #${i} ${show(got[i]!.event.data)} arrived at feed #${feed}, complete since feed #${want}`)
      }
    }
  }

  const sameData =
    got.length === whole.length && got.every((g, i) => g.event.data === whole[i]!.data)
  console.log(
    `${name}: ${chunks.length} chunks, whole-buffer parse ${whole.length} events, ` +
      `replay ${got.length} events, ${late} late, ${Math.max(0, expectedFeed.length - got.length)} never delivered, ` +
      `payloads ${sameData ? 'match' : 'DIFFER'}`,
  )
}

/**
 * The gateway's byte path: the response body is piped straight into the stream variant.
 * Bytes are re-cut at a fixed size, the way the socket reader hands them over.
 */
async function replayBytes(name: string, chunks: string[], size: number) {
  const bytes = new TextEncoder().encode(chunks.join(''))
  const whole: EventSourceMessage[] = []
  createParser({onEvent: (event) => whole.push(event)}).feed(chunks.join(''))

  const stream = new EventSourceParserStream()
  const writer = stream.writable.getWriter()
  const reader = stream.readable.getReader()
  const got: EventSourceMessage[] = []
  const reading = (async () => {
    for (;;) {
      const {done, value} = await reader.read()
      if (done) return
      got.push(value)
    }
  })()
  for (let i = 0; i < bytes.length; i += size) await writer.write(bytes.subarray(i, i + size))
  await writer.close()
  await reading

  let differ = 0
  for (const [i, event] of got.entries()) {
    if (event.data !== whole[i]?.data) {
      differ++
      if (differ <= 3) console.log(`  event #${i} ${show(event.data)} vs whole-buffer ${show(whole[i]?.data ?? '')}`)
    }
  }
  console.log(
    `${name} (bytes, ${size}-byte reads): stream ${got.length} events, whole-buffer parse ${whole.length} events, ${differ} payloads differ`,
  )
}

function syntheticDump(targetBytes: number): string {
  let seed = 12345
  const rand = () => {
    seed = (seed * 1103515245 + 12345) & 0x7fffffff
    return seed / 0x7fffffff
  }
  const parts: string[] = []
  let size = 0
  let n = 0
  while (size < targetBytes) {
    const token = 'x'.repeat(8 + Math.floor(rand() * 48))
    let ev = `id: ${n}\nevent: delta\ndata: {"n":${n},"tok":"${token}"}\n\n`
    // the intermediary injects CRLF heartbeats every few hundred events
    if (n % 300 === 7) ev += ': hb\r\n\r\n'
    parts.push(ev)
    size += ev.length
    n++
  }
  return parts.join('')
}

function bench() {
  const mb = opt('--mb', 8)
  const chunkSize = opt('--chunk', 65536)
  const dump = syntheticDump(mb * 1024 * 1024)
  const chunks: string[] = []
  for (let i = 0; i < dump.length; i += chunkSize) chunks.push(dump.slice(i, i + chunkSize))

  const times: number[] = []
  let events = 0
  for (let run = 0; run < 5; run++) {
    events = 0
    const parser = createParser({onEvent: () => events++})
    const t0 = performance.now()
    for (const chunk of chunks) parser.feed(chunk)
    times.push(performance.now() - t0)
  }
  times.sort((a, b) => a - b)
  const ms = times[2]!
  const mbps = dump.length / 1024 / 1024 / (ms / 1000)
  console.log(
    `bench: ${(dump.length / 1024 / 1024).toFixed(1)} MiB in ${chunks.length} chunks of ${chunkSize}, ` +
      `${events} events, median ${ms.toFixed(1)} ms, ${mbps.toFixed(1)} MB/s`,
  )
}

if (flag('--bench')) {
  bench()
} else {
  const path = fileURLToPath(new URL('../fixtures/gateway-capture.json', import.meta.url))
  const captures = JSON.parse(readFileSync(path, 'utf8')) as Record<string, string[]>
  for (const [name, chunks] of Object.entries(captures)) {
    if (flag('--stream')) await replayBytes(name, chunks, opt('--read', 61))
    else replay(name, chunks)
  }
}
