// Replays a recorded-style LLM tool call through the streaming repair API,
// once as a single write and once as small SSE-sized deltas, and compares.
//
//   node scripts/replay-toolcall.ts [contentKiB ...]
import { createHash } from 'node:crypto'
import { jsonrepairTransform } from '../src/stream.ts'

function rng(seed: number) {
  let s = seed >>> 0
  return () => {
    s = (s * 1664525 + 1013904223) >>> 0
    return s / 4294967296
  }
}

// a source file the model wants to write, already JSON-escaped like the model emits it
function sourceFile(kib: number, rand: () => number): string {
  const body = [
    '  const { id, name } = req.body; // \\"user\\" payload\\n',
    '  if (!id) return res.status(400).json({ error: \\"missing id\\" });\\n',
    '  for (let i = 0; i < items.length; i++) { total += items[i].price * (1 + tax); }\\n',
    '  log(`[${new Date().toISOString()}] saved ${name}`);\\n',
    '  return res.json({ ok: true, path: \\"/api/v1/users/\\" + id });\\n'
  ]
  let out = ''
  for (let n = 0; out.length < kib * 1024; n++) {
    out += `export function handler${n}(req, res) {\\n`
    const lines = 2 + Math.floor(rand() * 6)
    for (let k = 0; k < lines; k++) {
      out += body[Math.floor(rand() * body.length)]
    }
    out += '}\\n\\n'
  }
  return out
}

function document(kib: number): string {
  const rand = rng(kib)
  return (
    '```json\n' +
    '{"tool": "write_file", \'arguments\': {"path": "src/handler.ts", "overwrite": True, ' +
    `"content": "${sourceFile(kib, rand)}"}, "id": "call_${kib}",}\n` +
    '```'
  )
}

async function run(text: string, piece: (rand: () => number) => number): Promise<string> {
  const rand = rng(7)
  const t = jsonrepairTransform()
  const hash = createHash('sha256')
  t.on('data', (d) => hash.update(String(d)))
  const done = new Promise<string>((resolve, reject) => {
    t.on('end', () => resolve(hash.digest('hex').slice(0, 16)))
    t.on('error', reject)
  })
  for (let k = 0; k < text.length; ) {
    const n = piece(rand)
    t.write(text.slice(k, k + n))
    k += n
  }
  t.end()
  return done
}

const sizes = process.argv.slice(2).map(Number)
for (const kib of sizes.length ? sizes : [16, 48, 96, 512]) {
  const text = document(kib)
  const whole = await run(text, () => text.length).catch((e) => `ERROR ${e.message}`)
  const deltas = await run(text, (r) => 1 + Math.floor(r() * 24)).catch((e) => `ERROR ${e.message}`)
  console.log(
    `content=${String(kib).padStart(5)} KiB  single-write=${whole}  sse-deltas=${deltas}  ${whole === deltas ? 'same' : 'DIFFERENT'}`
  )
}
console.log(`peak rss: ${(process.resourceUsage().maxRSS / 1024).toFixed(1)} MiB`)
