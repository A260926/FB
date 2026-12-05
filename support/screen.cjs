const {PassThrough, Writable} = require('node:stream');
const blessed = require('../');
function createScreen({columns=30, rows=12}={}) {
  const input = new PassThrough();
  input.isTTY = true;
  input.setRawMode = () => {};
  const output = new Writable({write(chunk, encoding, done) {done();}});
  output.isTTY = true;
  output.columns = columns;
  output.rows = rows;
  const screen = blessed.screen({input, output, terminal:'xterm', smartCSR:false, autoPadding:true, fullUnicode:true, warnings:false, tput:false});
  return {screen, input, output,
    resize(width, height) {
      output.columns = width; output.rows = height;
      screen.program.cols = width; screen.program.rows = height;
      screen.program.emit('resize');
      screen.render();
    },
    click(x,y) {
      for (const action of ['mousedown','mouseup']) screen.program.emit('mouse',{x,y,action,button:'left'});
    },
    lines() {return screen.lines.map(line => line.map(cell=>cell[1]).join(''));},
    close() {screen.destroy(); input.destroy(); output.destroy();}
  };
}
module.exports = {blessed, createScreen};
