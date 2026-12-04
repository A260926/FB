const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
class Target {
  constructor() { this.style = {}; this.listeners = new Map(); this.clientHeight = 600; }
  addEventListener(type, fn) { const a = this.listeners.get(type) || []; if (!a.includes(fn)) a.push(fn); this.listeners.set(type, a); }
  removeEventListener(type, fn) { this.listeners.set(type, (this.listeners.get(type) || []).filter(f => f !== fn)); }
  dispatchEvent(e) { e.target ||= this; for (const fn of [...(this.listeners.get(e.type) || [])]) fn(e); return !e.defaultPrevented; }
}
function load(clock) {
  const root = path.resolve(__dirname, '..');
  const win = new Target();
  const doc = { defaultView: win, createElement() { const el = new Target(); el.ownerDocument = doc; return el; } };
  win.document = doc; win.PointerEvent = function() {}; win.navigator = { userAgent: 'node baseline' };
  const files = ['src/hammer.prefix.js', 'src/utils.js', 'src/input.js',
    ...fs.readdirSync(path.join(root, 'src/input')).filter(f => f.endsWith('.js')).sort().map(f => 'src/input/' + f),
    'src/touchaction.js', 'src/recognizer.js',
    ...fs.readdirSync(path.join(root, 'src/recognizers')).filter(f => f.endsWith('.js')).sort().map(f => 'src/recognizers/' + f),
    'src/hammer.js', 'src/manager.js', 'src/expose.js', 'src/hammer.suffix.js'];
  const module = { exports: {} };
  const timers = clock || {};
  vm.runInNewContext(files.map(f => fs.readFileSync(path.join(root, f), 'utf8')).join('\n'), {
    window: win, document: doc, navigator: win.navigator, module, exports: module.exports,
    setTimeout: timers.setTimeout || setTimeout, clearTimeout: timers.clearTimeout || clearTimeout, console,
  }, { filename: 'upstream-source.js' });
  const element = doc.createElement('div');
  function pointer(type, id, x, y) {
    const e = { type, pointerId: id, pointerType: 'touch', button: 0, buttons: 1,
      clientX: x, clientY: y, target: element, cancelable: true,
      preventDefault() { this.defaultPrevented = true; } };
    (type === 'pointerdown' ? element : win).dispatchEvent(e);
    return e;
  }
  return { Hammer: module.exports, win, doc, element, pointer };
}
module.exports = { Target, load };
