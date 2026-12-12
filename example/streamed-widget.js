'use strict'
const Parser = require('..')
const source = Buffer.from('TAP version 13\r\n# Subtest: 色域🟦\r\n' +
  '    ok 1 - 白点🎨\r\n    1..1\r\nok 1 - 色域🟦\r\n1..1')

function names (chunks) {
  const parser = new Parser()
  const observed = []
  parser.on('assert', res => observed.push(res.name))
  parser.on('child', child => child.on('assert', res => observed.push(res.name)))
  for (const chunk of chunks.slice(0, -1)) parser.write(chunk)
  parser.end(chunks[chunks.length - 1])
  return JSON.stringify(observed)
}
console.log('names, same report in one read:', names([source]))
const cut = source.indexOf(Buffer.from('🎨')) + 2
console.log('names, same report in two reads:', names([source.subarray(0, cut), source.subarray(cut)]))
