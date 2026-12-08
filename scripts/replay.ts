/**
 * Replays two synthetic SSE captures through `createParser()` and prints throughput.
 *
 *   node scripts/replay.ts            # default sizes
 *   node scripts/replay.ts 4          # payload of the large event in MiB
 *
 * - chat: ~2 MiB of short `data:` events, re-chunked at random boundaries
 * - tool-args: one event whose single `data:` line carries a large JSON blob,
 *   delivered in small network-sized pieces
 */
import {createParser} from '../src/index.ts'

const largeMiB = Number(process.argv[2] ?? 1)

function rng(seed: number) {
  let s = seed >>> 0
  return () => {
    s = (s * 1664525 + 1013904223) >>> 0
    return s / 0x100000000
  }
}

function chatCapture(): string {
  const parts: string[] = []
  let size = 0
  let i = 0
  while (size < 2 * 1024 * 1024) {
    const line = `id: ${i}\nevent: delta\ndata: {"index":${i},"delta":{"content":"token ${i % 97} "}}\n\n`
    parts.push(line)
    size += line.length
    i++
  }
  return parts.join('')
}

function toolArgsCapture(mib: number): string {
  const blob = 'x'.repeat(mib * 1024 * 1024)
  return `event: tool_call\ndata: {"name":"write_file","arguments":"${blob}"}\n\n`
}

function chunkRandom(body: string, min: number, max: number, seed: number): string[] {
  const rand = rng(seed)
  const out: string[] = []
  let pos = 0
  while (pos < body.length) {
    const n = min + Math.floor(rand() * (max - min + 1))
    out.push(body.slice(pos, pos + n))
    pos += n
  }
  return out
}

function run(name: string, body: string, chunks: string[]) {
  let events = 0
  let bytes = 0
  const parser = createParser({
    onEvent(evt) {
      events++
      bytes += evt.data.length
    },
  })
  const start = performance.now()
  for (const chunk of chunks) parser.feed(chunk)
  const ms = performance.now() - start
  const mbps = body.length / 1024 / 1024 / (ms / 1000)
  console.log(
    `${name.padEnd(10)} ${String(chunks.length).padStart(7)} chunks  ${String(events).padStart(6)} events  ${ms.toFixed(1).padStart(9)} ms  ${mbps.toFixed(1).padStart(8)} MiB/s`,
  )
  return bytes
}

const chat = chatCapture()
run('chat', chat, chunkRandom(chat, 1, 4096, 7))
const tool = toolArgsCapture(largeMiB)
run('tool-args', tool, chunkRandom(tool, 256, 1024, 11))
