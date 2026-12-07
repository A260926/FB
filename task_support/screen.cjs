const { PassThrough, Writable } = require('node:stream');
const blessed = require('../');
exports.openScreen = function(cols = 24, rows = 10) {
  const input = new PassThrough();
  let bytes = '';
  const output = new Writable({write(chunk, encoding, done) { bytes += chunk.toString(); done(); }});
  output.columns = cols; output.rows = rows; output.isTTY = true;
  const screen = blessed.screen({input, output, terminal:'xterm-256color',
    forceUnicode:true, fullUnicode:true, resizeTimeout:0, smartCSR:false, warnings:false});
  return {screen, input, output, bytes:()=>bytes,
    resize(c, r=rows) { output.columns=c; output.rows=r; output.emit('resize'); },
    key(name, ch) { screen.program.emit('keypress', ch, {name, full:name, ctrl:false, meta:false, shift:false}); },
    close() { screen.destroy(); input.destroy(); output.destroy(); }};
};
