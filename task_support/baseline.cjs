const assert = require('node:assert/strict');
const blessed = require('../');
const {openScreen} = require('./screen.cjs');
(async () => {
 const env = openScreen();
 try {
  const {screen} = env;
  const text = blessed.textarea({parent:screen,left:1,top:1,width:'90%',height:6,
    border:'line',padding:{left:1,right:1},value:'A中e\u0301B\n12345678901234567890',keys:true});
  text.focus(); screen.render();
  assert.equal(text.getValue(),'A中e\u0301B\n12345678901234567890');
  const row = screen.lines[2].map(cell=>cell[1]).join('');
  assert.ok(row.includes('A中')); assert.ok(row.includes('e\u0301B'));
  assert.equal(blessed.unicode.strWidth('A中e\u0301B'),5);
  console.log('BLESSED_REAL_CELLS_OK',JSON.stringify(row));
  text.readInput(()=>{}); await new Promise(resolve=>setImmediate(resolve));
  env.key('x','x'); assert.ok(text.getValue().endsWith('x'));
  env.key('backspace','\x7f'); assert.ok(text.getValue().endsWith('7890'));
  console.log('BLESSED_KEY_INPUT_OK');
  const oldWidth=text._clines.width;
  env.resize(14); screen.render();
  assert.equal(screen.width,14); assert.ok(text._clines.width<oldWidth);
  assert.ok(text._clines.length>3); assert.ok(text.childBase>=0);
  const narrow=text._clines.length;
  env.resize(24); screen.render();
  assert.equal(screen.width,24); assert.ok(text._clines.length<narrow);
  assert.equal(text.getValue(),'A中e\u0301B\n12345678901234567890');
  assert.ok(env.bytes().includes('中'));
  console.log('BLESSED_RESIZE_ROUNDTRIP_OK',JSON.stringify({narrow,wide:text._clines.length,bytes:env.bytes().length}));
 } finally {env.close();}
})().catch(error=>{console.error(error);process.exitCode=1;});
