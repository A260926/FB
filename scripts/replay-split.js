'use strict'
// Replays a captured-style backend session (COPY TO STDOUT + SELECT) through the
// parser the way a pooled connection sees it: socket reads of varying size.
// Run after `npm run build`:  node scripts/replay-split.js
const { Parser } = require('../dist/parser')
const buffers = require('../dist/testing/test-buffers').default

let state = 12345
const rand = () => {
  state = (state * 1103515245 + 12345) & 0x7fffffff
  return state / 0x7fffffff
}

function session(rows) {
  const out = [buffers.copyOut(3)]
  const sent = []
  for (let i = 0; i < rows; i++) {
    const line = `${i}\tcustomer_${i}\t${'x'.repeat(Math.floor(rand() * 900))}\n`
    sent.push(line)
    out.push(buffers.copyData(Buffer.from(line)))
  }
  out.push(buffers.copyDone(), buffers.commandComplete('COPY ' + rows), buffers.readyForQuery())
  out.push(buffers.rowDescription([{ name: 'id' }, { name: 'note' }]))
  for (let i = 0; i < rows / 4; i++) out.push(buffers.dataRow([String(i), 'Grüße ' + i]))
  out.push(buffers.commandComplete('SELECT ' + rows / 4), buffers.readyForQuery())
  return { wire: Buffer.concat(out), sent }
}

function socketReads(buf, maxRead) {
  const reads = []
  for (let a = 0; a < buf.length; ) {
    const n = 1 + Math.floor(rand() * maxRead)
    reads.push(Buffer.from(buf.subarray(a, a + n)))
    a += n
  }
  return reads
}

// 1) COPY rows kept by the consumer (e.g. queued into a writable stream)
const { wire, sent } = session(4000)
for (const maxRead of [65536, 16384, 1460]) {
  const parser = new Parser()
  const chunks = []
  let messages = 0
  for (const read of socketReads(wire, maxRead)) {
    parser.parse(read, (msg) => {
      messages++
      if (msg.name === 'copyData') chunks.push(msg.chunk)
    })
  }
  let bad = 0
  for (let i = 0; i < sent.length; i++) if (!chunks[i] || chunks[i].toString() !== sent[i]) bad++
  console.log(`reads<=${maxRead}: messages=${messages} copy rows=${chunks.length} rows differing from server=${bad}`)
}
