// Replays a recorded tool_call argument stream through the parser.
//
//   node bench/replay.ts [--chunk N | --random SEED] [--atomic] [--allocs] [file]
//
// --chunk N     feed the text N characters at a time (default 16)
// --random SEED feed it in pseudo-random pieces of 1..8 characters
// --atomic      prohibitPartialStrings + prohibitPartialNumbers
// --allocs      also count heap allocations made by addChunk/readValue
import { readFileSync } from "node:fs"
import { Session } from "node:inspector"
import { IncompleteJson } from "../index.ts"

const args = process.argv.slice(2)
const flag = (n: string) => args.includes(n)
const opt = (n: string) => {
  const i = args.indexOf(n)
  return i >= 0 ? args[i + 1] : undefined
}
const file =
  args.filter((a, i) => !a.startsWith("--") && !args[i - 1]?.match(/^--(chunk|random)$/))[0] ??
  new URL("./sample.json", import.meta.url).pathname
const text = readFileSync(file, "utf8")
const options = flag("--atomic")
  ? { prohibitPartialStrings: true, prohibitPartialNumbers: true }
  : {}

const chunks: string[] = []
if (opt("--random") !== undefined) {
  let s = Number(opt("--random")) >>> 0
  for (let i = 0; i < text.length; ) {
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0
    const n = 1 + (s % 8)
    chunks.push(text.slice(i, i + n))
    i += n
  }
} else {
  const n = Number(opt("--chunk") ?? 16)
  for (let i = 0; i < text.length; i += n) chunks.push(text.slice(i, i + n))
}

let idx = 0
const readable = new ReadableStream<string>({
  pull(c) {
    if (idx < chunks.length) c.enqueue(chunks[idx++])
    else c.close()
  },
})

const t0 = performance.now()
let events = 0
let last: unknown
for await (const v of IncompleteJson.fromReadable<any>(readable, options)) {
  events++
  last = v
}
const ms = performance.now() - t0
const same = JSON.stringify(last) === JSON.stringify(JSON.parse(text))
console.log(
  `${text.length} chars, ${chunks.length} chunks, ${events} events, final ${same ? "matches" : "DIFFERS from"} JSON.parse, ${ms.toFixed(1)} ms`,
)

if (flag("--allocs")) {
  const run = () => {
    const p = new IncompleteJson<any>(options)
    for (const c of chunks) {
      p.addChunk(c)
      p.readValue()
    }
    p.done()
    p.readValue()
  }
  run()
  const count = (fn: () => void) => {
    const s = new Session()
    s.connect()
    const post = (m: string, p = {}) => s.post(m, p, (e) => { if (e) throw e })
    post("HeapProfiler.enable")
    post("HeapProfiler.startTrackingHeapObjects", { trackAllocations: true })
    fn()
    const parts: string[] = []
    s.on("HeapProfiler.addHeapSnapshotChunk", (m: any) => parts.push(m.params.chunk))
    post("HeapProfiler.stopTrackingHeapObjects", { reportProgress: false })
    s.disconnect()
    const snap = JSON.parse(parts.join(""))
    const f: string[] = snap.snapshot.meta.trace_node_fields
    const w = f.length, ci = f.indexOf("count"), ch = f.indexOf("children")
    let total = 0
    const walk = (a: number[] | any[]) => {
      for (let i = 0; i < a.length; i += w) {
        total += a[i + ci]
        walk(a[i + ch])
      }
    }
    walk(snap.trace_tree)
    return total
  }
  const n = count(run) - count(() => {})
  console.log(`heap allocations: ${n} (${(n / text.length).toFixed(2)} per input char)`)
}
