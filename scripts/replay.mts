// Replays a libp2p-style message exchange through the decoder, once as a
// single buffer and then re-chunked the way a slow socket delivers it, and
// reports how much heap the decoder allocates per byte on the wire.
// Usage: node scripts/replay.mts [messages=2000] [seed=7]
import v8 from 'node:v8'
import { decode, encode } from '../src/index.ts'

const count = Number(process.argv[2] ?? 2000)
let state = Number(process.argv[3] ?? 7) >>> 0
const rand = (): number => {
  state = (Math.imul(state, 1664525) + 1013904223) >>> 0
  return state / 4294967296
}

function wireOf (messages: Uint8Array[]): Uint8Array {
  return Uint8Array.from(Buffer.concat([...encode(messages)]))
}

function rechunk (wire: Uint8Array, max: number): Uint8Array[] {
  const out: Uint8Array[] = []
  for (let off = 0; off < wire.byteLength;) {
    const n = 1 + Math.floor(rand() * max)
    out.push(wire.slice(off, off + n))
    off += n
  }
  return out
}

// hands out chunks without allocating per step, so the numbers below are the
// decoder's own allocations
function source (chunks: Uint8Array[]): Iterable<Uint8Array> {
  let i = 0
  const result = { done: false, value: undefined as any }
  const it = {
    next () {
      result.done = i >= chunks.length
      result.value = result.done ? undefined : chunks[i++]
      return result
    },
    [Symbol.iterator] () { return it }
  }
  return it
}

function run (chunks: Uint8Array[]): { frames: Uint8Array[], error?: string, allocated: number } {
  const frames: Uint8ArrayLike[] = []
  let error: string | undefined
  const before = v8.getHeapStatistics().total_allocated_bytes
  try {
    for (const frame of decode(source(chunks))) frames.push(frame)
  } catch (err: any) {
    error = err.code ?? err.message
  }
  const allocated = v8.getHeapStatistics().total_allocated_bytes - before
  return { frames: frames.map(f => f.subarray()), error, allocated }
}
type Uint8ArrayLike = { subarray: () => Uint8Array }

function same (a: Uint8Array[], b: Uint8Array[]): boolean {
  return a.length === b.length && a.every((f, i) => Buffer.compare(f, b[i]) === 0)
}

// 1. mixed traffic: small control messages, empty acks, the odd bigger payload
const messages: Uint8Array[] = []
for (let i = 0; i < count; i++) {
  const r = rand()
  const len = r < 0.15 ? 0 : r < 0.85 ? Math.floor(rand() * 100) : Math.floor(rand() * 3000)
  const msg = new Uint8Array(len)
  for (let j = 0; j < len; j++) msg[j] = Math.floor(rand() * 256)
  messages.push(msg)
}
const wire = wireOf(messages)
console.log(`mixed traffic: ${messages.length} messages, ${wire.byteLength} bytes on the wire`)
for (const [label, max] of [['single buffer', 0], ['1-byte reads', 1], ['reads of 1-8 bytes', 8], ['reads of 1-512 bytes', 512]] as const) {
  const { frames, error } = run(max === 0 ? [wire] : rechunk(wire, max))
  const ok = error == null && same(frames, messages)
  console.log(`  ${label.padEnd(22)} frames=${String(frames.length).padStart(5)}${error != null ? ` error=${error}` : ''}  ${ok ? 'match' : 'MISMATCH'}`)
}

// 2. allocation on chatty small-message traffic (1-127 byte messages)
const small: Uint8Array[] = []
for (let i = 0; i < 6000; i++) {
  const msg = new Uint8Array(1 + Math.floor(rand() * 127))
  for (let j = 0; j < msg.byteLength; j++) msg[j] = (i + j) & 255
  small.push(msg)
}
const smallWire = wireOf(small)
console.log(`small messages: ${small.length} messages, ${smallWire.byteLength} bytes on the wire`)
for (const [label, max] of [['1-byte reads', 1], ['reads of 1-16 bytes', 16]] as const) {
  const chunks = rechunk(smallWire, max)
  for (let w = 0; w < 3; w++) run(chunks)
  const res = [run(chunks), run(chunks), run(chunks)]
  const best = Math.min(...res.map(r => r.allocated))
  const ok = res[0].error == null && same(res[0].frames, small)
  console.log(`  ${label.padEnd(22)} ${ok ? 'match' : 'MISMATCH'}  heap allocated per wire byte: ${(best / smallWire.byteLength).toFixed(1)}`)
}
