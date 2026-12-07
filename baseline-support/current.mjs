import assert from 'node:assert/strict';
import hs from '../src/_hyperscript.js';
// A narrow adapter for the existing event/cleanup API, not a browser emulator.
class Target extends EventTarget {
  isConnected = true;
  removeAttribute() {}
  getAttribute() { return null; }
  querySelectorAll() { return []; }
}
globalThis.Element = Target;
globalThis.Node = Target;
const runtime = hs.internals.runtime;
const form = new Target();
const inputs = [
  { name: 'name', value: 'initial', type: 'text' },
  { name: 'tag', value: 'same', type: 'checkbox', checked: true },
  { name: 'tag', value: 'same', type: 'checkbox', checked: true },
  { name: 'tag', value: 'off', type: 'checkbox', checked: false },
  { name: 'mode', value: 'a', type: 'radio', checked: false },
  { name: 'mode', value: 'b', type: 'radio', checked: true },
  { name: 'multi', value: 'same', type: 'select-multiple', options: [
    { value: 'same', selected: true }, { value: 'same', selected: true },
    { value: 'other', selected: false }
  ] }
];
form.querySelectorAll = () => inputs;
assert.deepEqual(hs('x as Values', { locals: { x: form } }), {
  name: 'initial', tag: ['same', 'same'], mode: 'b', multi: ['same', 'same']
});
assert.equal(hs('1 + (2 * 3)'), 7);
console.log('VALUES_PRODUCTION_OK repeated-names=2 selected-options=2');
hs('behavior Baseline on input set my.note to my.value end end');
const a = new Target(), b = new Target();
a.value = 'first'; b.value = 'second';
const behavior = hs.parse('install Baseline');
assert.deepEqual(behavior.errors, []);
behavior.apply(a, a, null, runtime);
behavior.apply(b, b, null, runtime);
a.dispatchEvent(new Event('input'));
b.dispatchEvent(new Event('input'));
assert.equal(a.note, 'first'); assert.equal(b.note, 'second');
a.value = 'changed'; a.dispatchEvent(new Event('input'));
assert.equal(a.note, 'changed'); assert.equal(b.note, 'second');
assert.equal(a._hyperscript.listeners.length, 1);
console.log('BEHAVIOR_PRODUCTION_OK targets=2');
runtime.cleanup(a);
a.value = 'after-cleanup'; a.dispatchEvent(new Event('input'));
assert.equal(a.note, 'changed');
assert.equal(a._hyperscript, undefined);
b.value = 'still-live'; b.dispatchEvent(new Event('input'));
assert.equal(b.note, 'still-live');
console.log('CLEANUP_PRODUCTION_OK removed=1 other-target-live=1');
console.log('CHECK_CURRENT_OK cases=3');
