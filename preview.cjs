'use strict';
const fs = require('node:fs');
const ase = require('./');
const rgb = Buffer.from('00010000001a0003004100420000524742203f80000000000000000000000002','hex');
function piece(tag, content) {
  const head = Buffer.alloc(6);
  head.writeUInt16BE(tag);
  head.writeUInt32BE(content.length, 2);
  return Buffer.concat([head, content]);
}
const title = Buffer.from('000200470000','hex');
const file = Buffer.concat([Buffer.from('415345460001000000000003','hex'),
  piece(0xc001, title), rgb, piece(0xc002, Buffer.alloc(0))]);
const ordinary = fs.readFileSync(require('node:path').join(__dirname,'sample.ase'));
let swatches;
try {
  swatches = ase.decode(file);
  console.log('grouped palette:', swatches.groups.length, swatches.colors.length);
} catch (err) {
  console.log('grouped palette:', err.name);
}
console.log('flat sample:', ase.decode(ordinary).colors.length);
try {
  if (swatches) ase.encode(swatches);
  else ase.encode({version:'1.0',colors:[],groups:[]});
  console.log('save palette: done');
} catch (err) {
  console.log('save palette:', err.name);
}
