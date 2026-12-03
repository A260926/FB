const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { JSDOM } = require('jsdom');
const dom = new JSDOM('<!doctype html><body><button id="editor">Editor</button><input id="text"></body>', {runScripts: 'outside-only', url: 'http://localhost/'});
const w = dom.window;
const d = w.document;
const previousGlobal = {name: 'previous-global'};
w.hotkeys = previousGlobal;
w.eval(fs.readFileSync(path.join(__dirname, '../dist/hotkeys-js.umd.cjs'), 'utf8'));
const h = w.hotkeys;
let assertions = 0;
const plain = value => JSON.parse(JSON.stringify(value));
function eq(actual, expected) { assert.deepEqual(plain(actual), expected); assertions++; }
function keyboard(type, key, code, keyCode, extra = {}, target = d.body) {
  target.dispatchEvent(new w.KeyboardEvent(type, {key, code, keyCode, which: keyCode, bubbles: true, cancelable: true, ...extra}));
}
function tap(key, code, keyCode, extra = {}, target) {
  keyboard('keydown', key, code, keyCode, extra, target);
  keyboard('keyup', key, code, keyCode, extra, target);
}
try {
  let ordinary = 0;
  h('k', () => ordinary++);
  tap('k', 'KeyK', 75);
  eq(ordinary, 1);
  eq(h.getPressedKeyCodes(), []);
  tap('k', 'KeyK', 75, {}, d.querySelector('#text'));
  eq(ordinary, 1);
  tap('k', 'KeyK', 75, {}, d.querySelector('#editor'));
  eq(ordinary, 2);
  h.unbind();

  const scopeCalls = [];
  h('a', {scope: 'editor'}, () => scopeCalls.push('editor'));
  h('a', {scope: 'other'}, () => scopeCalls.push('other'));
  h('*', () => scopeCalls.push('global'));
  h.setScope('editor');
  tap('a', 'KeyA', 65);
  eq(scopeCalls, ['global', 'editor']);
  eq(h.getScope(), 'editor');
  h.unbind();
  h.setScope('all');

  const traces = [];
  h('ctrl+a', {scope: 'manual'}, (event, handler) => {
    traces.push(['outer', event.key, event.ctrlKey, h.getPressedKeyCodes(), handler.keys]);
    h.trigger('alt+b', 'manual');
    traces.push(['restored-outer', h.getPressedKeyCodes(), h.ctrl, h.alt]);
  });
  h('alt+b', {scope: 'manual'}, () => traces.push(['inner', h.getPressedKeyCodes(), h.ctrl, h.alt]));
  keyboard('keydown', 'z', 'KeyZ', 90);
  h.trigger('ctrl+a', 'manual');
  eq(traces, [['outer', 'a', true, [17, 65], [17, 65]], ['inner', [18, 66], false, true], ['restored-outer', [17, 65], true, false]]);
  eq(h.getPressedKeyCodes(), [90]);
  keyboard('keyup', 'z', 'KeyZ', 90);
  eq(h.getPressedKeyCodes(), []);
  h.unbind();

  h('ctrl+x', () => {});
  for (const event of ['blur', 'afterprint', 'fullscreenchange']) {
    keyboard('keydown', 'Control', 'ControlLeft', 17, {ctrlKey: true});
    keyboard('keydown', 'x', 'KeyX', 88, {ctrlKey: true});
    eq(h.getPressedKeyCodes(), [17, 88]);
    eq(h.ctrl, true);
    (event === 'fullscreenchange' ? d : w).dispatchEvent(new w.Event(event));
    eq(h.getPressedKeyCodes(), []);
    eq(h.ctrl, false);
  }
  let fired = 0;
  h('n', () => fired++);
  tap('n', 'KeyN', 78);
  eq(fired, 1);
  h.unbind();
  tap('n', 'KeyN', 78);
  eq(fired, 1);
  eq(h.getAllKeyCodes(), []);
  eq(h.noConflict(true) === h, true);
  eq(w.hotkeys === previousGlobal, true);
  console.log(`normal hotkeys assertions=${assertions}; ordinary=${ordinary}; nestedTrigger=restored; bindings=${h.getAllKeyCodes().length}`);
} finally {
  dom.window.close();
}
