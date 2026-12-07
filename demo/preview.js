import * as os from 'qjs:os';
globalThis.os = os;
globalThis.phase = 0;
Promise.resolve().then(() => emit('microtask'));
os.setTimeout(() => { phase++; emit('timeout'); }, 0);
os.sleepAsync(0).then(() => { phase++; emit('sleep'); });
let ticks = 0;
const interval = os.setInterval(() => {
  phase++; emit('interval'+(++ticks));
  if(ticks===2) os.clearInterval(interval);
}, 1);
