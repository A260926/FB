// Replays a tar archive through extract() the way our upload service sees it:
// once as a single buffer and once in randomly sized network chunks, then
// compares what came out. With --big it streams one large generated entry and
// reports the peak memory of this process.
//
//   node example/replay.js [file.tar] [--seed N] [--max-chunk N] [--rounds N]   (default sample, chunks up to 1400 bytes)
//   node --expose-gc example/replay.js --big 64 [--chunk BYTES]   (gc makes the buffer numbers stable)

const fs = require('fs')
const crypto = require('crypto')
const tar = require('..')
const headers = require('../headers')

const args = process.argv.slice(2)
const opt = (name, def) => {
  const i = args.indexOf(name)
  return i === -1 ? def : Number(args[i + 1])
}
const file = args.find((a, i) => !a.startsWith('--') && (i === 0 || !args[i - 1].startsWith('--')))

function rng (seed) {
  let x = seed >>> 0 || 1
  return () => {
    x ^= x << 13; x >>>= 0
    x ^= x >>> 17
    x ^= x << 5; x >>>= 0
    return x / 4294967296
  }
}

function sample () {
  return new Promise((resolve) => {
    const pack = tar.pack()
    const parts = []
    const dir = '上传/项目资料/第二季度/'
    for (let i = 0; i < 12; i++) {
      const name = dir + '客户反馈汇总-' + i + '-' + '📦'.repeat(i % 4) + '-附件说明文档.txt'
      const body = Buffer.from('第 ' + i + ' 份 ' + 'x'.repeat(i * 97))
      pack.entry({ name, mtime: new Date(1700000000000), pax: { comment: '备注 ' + i + ' ✓' } }, body)
      pack.entry({ name: 'plain-' + i + '.bin', mtime: new Date(1700000000000) }, crypto.createHash('sha256').update(String(i)).digest())
    }
    pack.finalize()
    pack.on('data', (d) => parts.push(d))
    pack.on('end', () => resolve(Buffer.concat(parts)))
  })
}

function run (buf, chunks) {
  return new Promise((resolve, reject) => {
    const out = []
    const ex = tar.extract()
    ex.on('entry', (h, stream, next) => {
      const hash = crypto.createHash('sha1')
      let n = 0
      stream.on('data', (d) => { hash.update(d); n += d.byteLength })
      stream.on('end', () => {
        out.push({ name: h.name, linkname: h.linkname, type: h.type, size: h.size, pax: h.pax || null, bytes: n, sha1: hash.digest('hex') })
        next()
      })
    })
    ex.on('error', reject)
    ex.on('finish', () => resolve(out))
    let off = 0
    for (const len of chunks) {
      ex.write(buf.subarray(off, off + len))
      off += len
    }
    ex.end()
  })
}

async function replay () {
  const buf = file ? fs.readFileSync(file) : await sample()
  const seed = opt('--seed', 1)
  const max = opt('--max-chunk', 1400)
  const rounds = opt('--rounds', 20)
  const whole = await run(buf, [buf.length])
  console.log('archive %d bytes, %d entries (whole-buffer parse)', buf.length, whole.length)
  let bad = 0
  for (let r = 0; r < rounds; r++) {
    const rand = rng(seed + r)
    const chunks = []
    for (let left = buf.length; left > 0;) {
      const n = Math.min(left, 1 + Math.floor(rand() * max))
      chunks.push(n)
      left -= n
    }
    const got = await run(buf, chunks)
    const i = got.findIndex((e, k) => JSON.stringify(e) !== JSON.stringify(whole[k]))
    if (i !== -1 || got.length !== whole.length) {
      bad++
      const k = i === -1 ? Math.min(got.length, whole.length) : i
      console.log('seed %d: entry #%d differs\n  whole:   %j\n  chunked: %j', seed + r, k, whole[k], got[k])
    }
  }
  console.log('%d/%d chunked replays differ from the whole-buffer parse', bad, rounds)
}

function big (mib) {
  const size = mib * 1024 * 1024
  const mtime = new Date(1700000000000)
  const header = headers.encode({ name: 'dump/big.bin', size, mode: 0o644, mtime, type: 'file', uid: 0, gid: 0 })
  const block = Buffer.alloc(opt('--chunk', 64 * 1024), 0x61)
  const ex = tar.extract()
  let peak = 0
  let peakBuffers = 0
  let seen = 0
  let events = 0
  let left = size
  let writes = 0
  const measure = () => {
    if (global.gc) global.gc()
    const m = process.memoryUsage()
    peak = Math.max(peak, m.rss)
    peakBuffers = Math.max(peakBuffers, m.arrayBuffers)
  }
  let sentHeader = false

  ex.on('entry', (h, stream, next) => {
    stream.on('data', (d) => { seen += d.byteLength; events++ })
    stream.on('end', next)
  })
  ex.on('finish', () => {
    measure()
    console.log('entry of %d MiB in %d byte writes: %d bytes delivered in %d data events, peak rss %d MiB, peak live buffers %s MiB',
      mib, block.length, seen, events, Math.round(peak / 1048576), (peakBuffers / 1048576).toFixed(1))
  })

  function pump () {
    while (true) {
      let chunk
      if (!sentHeader) {
        chunk = header
        sentHeader = true
      } else if (left > 0) {
        chunk = Buffer.from(block.subarray(0, Math.min(left, block.length)))
        left -= chunk.byteLength
      } else {
        ex.end(Buffer.alloc(1024 + ((512 - (size % 512)) % 512)))
        return
      }
      if (++writes % Math.max(1, Math.floor(1048576 / block.length)) === 0) measure()
      if (!ex.write(chunk)) return ex.once('drain', pump)
    }
  }
  pump()
}

if (args.includes('--big')) big(opt('--big', 64))
else replay()
