'use strict';
// Replays a captured pty byte stream through the parser core the way the terminal
// feeds it (UTF-8 decode -> parse), once as a single write and once as the pty
// delivered it in small reads, and compares the resulting handler events.
// A second part streams a large inline image (OSC 1337) and reports heap usage.
const fs = require('fs');
const path = require('path');
const out = p => require(path.join(__dirname, '..', 'out', 'common', p));
const { EscapeSequenceParser } = out('parser/EscapeSequenceParser');
const { OscHandler } = out('parser/OscParser');
const { DcsHandler } = out('parser/DcsParser');
const { ApcHandler } = out('parser/ApcParser');
const { Utf8ToUtf32 } = out('input/TextDecoder');

function terminal() {
  const p = new EscapeSequenceParser();
  const events = [];
  let text = null;
  const flush = () => { if (text !== null) { events.push('print ' + JSON.stringify(text)); text = null; } };
  const ev = e => { flush(); events.push(e); };
  p.setPrintHandler((d, s, e) => { let t = ''; for (let i = s; i < e; i++) t += String.fromCodePoint(d[i]); text = (text || '') + t; });
  p.setExecuteHandlerFallback(c => ev('exec 0x' + c.toString(16)));
  p.setCsiHandlerFallback((id, params) => ev('csi ' + p.identToString(id) + ' ' + JSON.stringify(params.toArray())));
  p.setEscHandlerFallback(id => ev('esc ' + p.identToString(id)));
  for (const n of [0, 2, 7, 8, 52, 133, 1337]) p.registerOscHandler(n, new OscHandler(d => { ev('osc ' + n + ' len=' + d.length + ' ' + JSON.stringify(d.slice(0, 40))); return true; }));
  p.registerDcsHandler({ intermediates: '$', final: 'q' }, new DcsHandler(d => { ev('dcs $q ' + JSON.stringify(d.slice(0, 40))); return true; }));
  p.registerDcsHandler({ final: 'q' }, new DcsHandler((d, ps) => { ev('dcs q ' + JSON.stringify(ps.toArray()) + ' len=' + d.length); return true; }));
  p.registerApcHandler({ final: 'G' }, new ApcHandler(d => { ev('apc G len=' + d.length); return true; }));
  const dec = new Utf8ToUtf32();
  const buf = new Uint32Array(131072);
  return {
    write(bytes) { for (let x = 0; x < bytes.length; x += buf.length) { const n = dec.decode(bytes.subarray(x, x + buf.length), buf); p.parse(buf, n); } },
    events() { flush(); return events; }
  };
}

const file = process.argv[2] || path.join(__dirname, '..', 'samples', 'capture.bin');
const capture = fs.readFileSync(file);
const whole = terminal();
whole.write(capture);
const a = whole.events();

const seed = Number(process.env.REPLAY_SEED || 7);
let s = seed;
const rnd = () => { s = (s * 1103515245 + 12345) % 2147483648; return s / 2147483648; };
const piecewise = terminal();
let reads = 0;
for (let i = 0; i < capture.length;) { const n = 1 + Math.floor(rnd() * 24); piecewise.write(capture.subarray(i, i + n)); i += n; reads++; }
const b = piecewise.events();

console.log('capture: %d bytes, single write -> %d events, %d pty reads (REPLAY_SEED=%d) -> %d events', capture.length, a.length, reads, seed, b.length);
let shown = 0;
for (let i = 0, j = 0; i < Math.max(a.length, b.length) && shown < 5; i++, j++) {
  if (a[i] !== b[j]) { console.log('  #%d\n    single : %s\n    pty    : %s', i, a[i] || '<none>', b[j] || '<none>'); shown++; }
}
if (!shown) console.log('  events identical');

// large inline image over OSC 1337, delivered in pty-sized reads
const mb = Number(process.env.REPLAY_IMAGE_MB || 4);
const t = terminal();
const head = Buffer.from('\x1b]1337;File=name=cGljLnBuZw==;inline=1:');
const alpha = Buffer.from('ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/');
const body = Buffer.alloc(mb * 1024 * 1024);
for (let i = 0; i < body.length; i++) body[i] = alpha[(i * 2654435761 >>> 7) & 63];
const gc = global.gc || (() => {});
gc(); const before = process.memoryUsage();
t.write(head);
for (let i = 0; i < body.length; i += 1000) t.write(body.subarray(i, i + 1000));
gc(); const during = process.memoryUsage();
t.write(Buffer.from('\x07'));
gc(); const after = process.memoryUsage();
const MiB = x => (x / 1048576).toFixed(1) + ' MiB';
console.log('inline image: %s base64 payload; heap before %s, while receiving %s (+%s), after %s',
  MiB(body.length), MiB(before.heapUsed), MiB(during.heapUsed), MiB(during.heapUsed - before.heapUsed), MiB(after.heapUsed));
console.log('  ' + t.events().filter(e => e.startsWith('osc')).join('\n  '));
