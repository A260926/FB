const csv = require('./index')
const { once } = require('events')
const { Readable } = require('stream')

async function read(parts, options = {}) {
  const parser = csv({ escape: '\\', outputByteOffset: true, ...options })
  const rows = []
  parser.on('data', row => rows.push(row))
  Readable.from(parts).pipe(parser)
  await once(parser, 'end')
  return rows
}

async function main() {
  const input = Buffer.from('take,note\nA18,"pre \\"hold\\"\n再接"\nA19,end\n')
  const escape = input.indexOf(92)
  console.log('whole', JSON.stringify(await read([Buffer.from(input)])))
  console.log('split escape', JSON.stringify(await read([input.subarray(0, escape + 1), input.subarray(escape + 1)].map(x => Buffer.from(x)))))
  const annotation = 'move2345'
  const frames = Array.from({ length: 48 }, () => annotation + ',' + 'x'.repeat(160) + '\n')
  const data = Buffer.from(frames.join(''))
  const rows = await read([data], { headers: ['take', null], raw: true })
  const values = rows.map(record => record.row.take)
  const backing = [...new Set(values.map(value => value.buffer))].reduce((n, buffer) => n + buffer.byteLength, 0)
  console.log('raw payload and retained backing bytes', values.reduce((n, value) => n + value.byteLength, 0), backing)
}

main().catch(error => { console.error(error); process.exitCode = 1 })
