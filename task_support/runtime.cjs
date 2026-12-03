// Event delivery only. All position and gesture computations use production Gesto.
require('./build.cjs');
class Target {
  constructor() { this.listeners = new Map(); this.tagName = 'DIV'; }
  addEventListener(type, fn) {
    const entries = this.listeners.get(type) || [];
    if (!entries.includes(fn)) entries.push(fn);
    this.listeners.set(type, entries);
  }
  removeEventListener(type, fn) {
    this.listeners.set(type, (this.listeners.get(type) || []).filter(f => f !== fn));
  }
  dispatchEvent(e) {
    e.target ||= this;
    for (const fn of [...(this.listeners.get(e.type) || [])]) fn(e);
    return !e.defaultPrevented;
  }
}
function load() {
  const win = new Target();
  const doc = { activeElement: null, defaultView: win, documentElement: { style: {} }, body: { style: {} } };
  win.document = doc;
  win.postMessage = () => {};
  win.blur = () => {};
  win.self = win;
  global.window = win;
  global.document = doc;
  const element = new Target();
  element.ownerDocument = doc;
  const Gesto = require('./build/index.js').default;
  function touch(type, points, changed = points) {
    const convert = a => a.map(([identifier, clientX, clientY]) => ({ identifier, clientX, clientY, target: element }));
    const e = { type, touches: convert(points), changedTouches: convert(changed),
      target: element, cancelable: true, preventDefault() { this.defaultPrevented = true; } };
    (type === 'touchstart' ? element : win).dispatchEvent(e);
    return e;
  }
  return { Gesto, win, doc, element, touch };
}
module.exports = { Target, load };
