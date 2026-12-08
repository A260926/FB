// Replays a long assistant answer through `micromark/stream` the way a chat
// front end receives it: small text deltas, one `write` per delta.
//
//   node --import ./scripts/register.mjs scripts/llm-replay.mjs [KiB] [seed]
//
// Prints how much HTML came out before `end()`, peak RSS, CPU time, and
// whether the streamed HTML equals `micromark(fullText)`.
import {micromark} from 'micromark'
import {stream} from 'micromark/stream'

const kib = Number(process.argv[2] || 512)
let state = Number(process.argv[3] || 7) >>> 0
function random() {
  state = (state * 1_103_515_245 + 12_345) >>> 0
  return state / 4_294_967_296
}
function pick(list) {
  return list[Math.floor(random() * list.length)]
}

const words = (
  'the request is retried with backoff when the upstream gateway returns ' +
  'a transient error so callers should treat **idempotent** writes as safe ' +
  'and use `retry_after` from the response 中文说明 也会混在 回答里 ✅ ' +
  '[docs](https://example.com/retry) _note_ &amp; more'
).split(' ')

function sentence() {
  let out = ''
  const n = 8 + Math.floor(random() * 18)
  for (let i = 0; i < n; i++) out += (i ? ' ' : '') + pick(words)
  return out + '.'
}

function paragraph() {
  let out = ''
  const n = 2 + Math.floor(random() * 5)
  for (let i = 0; i < n; i++) out += (i ? (random() < 0.3 ? '\n' : ' ') : '') + sentence()
  return out + '\n'
}

function block() {
  const r = random()
  if (r < 0.4) return paragraph()
  if (r < 0.52) return '## ' + sentence().slice(0, 40) + '\n'
  if (r < 0.7) {
    let out = ''
    const n = 2 + Math.floor(random() * 4)
    for (let i = 0; i < n; i++) out += '- ' + sentence() + '\n'
    return out
  }
  if (r < 0.85) {
    let out = '```ts\n'
    const n = 3 + Math.floor(random() * 10)
    for (let i = 0; i < n; i++) out += '  const v' + i + ' = await client.call(' + i + ')\n'
    return out + '```\n'
  }
  return '> ' + sentence() + '\n'
}

let text = ''
while (text.length < kib * 1024) text += block() + '\n'

const deltas = []
for (let i = 0; i < text.length; ) {
  const size = 1 + Math.floor(random() * 12)
  deltas.push(text.slice(i, i + size))
  i += size
}

const started = performance.now()
const cpu = process.cpuUsage()
const md = stream()
let html = ''
let beforeEnd = 0
let events = 0
let eventsBeforeEnd = 0
let ended = false
md.on('data', function (chunk) {
  html += chunk
  events++
  if (!ended) {
    beforeEnd += chunk.length
    eventsBeforeEnd++
  }
})
for (const delta of deltas) md.write(delta)
ended = true
md.end()
const used = process.cpuUsage(cpu)
const wall = performance.now() - started
const peak = process.resourceUsage().maxRSS

const expected = micromark(text)
console.log('input        %s KiB in %d deltas', (text.length / 1024).toFixed(0), deltas.length)
console.log('data events  %d (%d before end)', events, eventsBeforeEnd)
console.log('html before end() %d of %d chars', beforeEnd, html.length)
console.log('cpu          %d ms (wall %d ms)', Math.round((used.user + used.system) / 1000), Math.round(wall))
console.log('peak rss     %d MiB (while streaming)', Math.round(peak / 1024))
console.log('equal to micromark(full): %s', html === expected)
