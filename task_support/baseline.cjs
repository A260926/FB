'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const {install} = require('./dom.cjs');
const {document, window, fire} = install();
const root = path.resolve(__dirname, '..');
// Reuse the runtime dependency modules already shipped by upstream. Do not run
// its bundled Dragula entry; execute the editable root production sources below.
const bundle = fs.readFileSync(path.join(root, 'dist/dragula.js'), 'utf8');
const suffix = '},{},[2])(2)';
assert.equal(bundle.split(suffix).length, 2, 'known upstream Browserify transport');
const context = vm.createContext({document, window, navigator: window.navigator, console, setTimeout, clearTimeout, setImmediate, clearImmediate, module: {exports: {}}, exports: {}});
vm.runInContext(bundle.replace(suffix, '},{},[])'), context, {filename: 'dist/dragula.js'});
const bundledRequire = context.module.exports;
assert.equal(typeof bundledRequire, 'function');
function loadSource(name, requireFn) {
  const module = {exports: {}};
  const fn = vm.runInContext('(function(require,module,exports,global){\n' + fs.readFileSync(path.join(root, name), 'utf8') + '\n})', context, {filename: name});
  fn(requireFn, module, module.exports, window);
  return module.exports;
}
const classes = loadSource('classes.js', () => {throw new Error('Unexpected dependency');});
const dragula = loadSource('dragula.js', name => {
  if (name === './classes') return classes;
  if (name === 'contra/emitter') return bundledRequire(5);
  if (name === 'crossvent') return bundledRequire(6);
  throw new Error('Unexpected dependency: ' + name);
});
function element(parent) {const el = document.createElement('div'); if (parent) parent.appendChild(el); return el;}
const source = element(document.body), destination = element(document.body);
const first = element(source), second = element(source);
const drake = dragula([source, destination]);
const events = [];
for (const name of ['drag', 'cancel', 'drop', 'dragend']) drake.on(name, (...args) => events.push({name, args}));
assert.equal(drake.canMove(first), true);
drake.start(first); assert.equal(drake.dragging, true);
destination.appendChild(first); drake.cancel(true);
assert.equal(source.children[0], first); assert.equal(source.children[1], second);
assert.deepEqual(events.map(e => e.name), ['drag', 'cancel', 'dragend']);
drake.start(first); destination.appendChild(first); drake.end();
assert.deepEqual(events.slice(3).map(e => e.name), ['drag', 'drop', 'dragend']);
assert.equal(events[4].args[1], destination); assert.equal(events[4].args[2], source);
drake.destroy();
console.log('DRAGULA_SOURCE_CANCEL_DROP_OK');
// Existing, unscoped instances both recognize a nested card independently.
const outer = element(document.body), panel = element(outer), inner = element(panel), card = element(inner);
const parentDrake = dragula([outer]); const childDrake = dragula([inner]);
assert.equal(parentDrake.canMove(card), true); assert.equal(childDrake.canMove(card), true);
parentDrake.destroy(); childDrake.destroy();
console.log('DRAGULA_EXISTING_INDEPENDENT_NESTED_OK');
const mouseSource = element(document.body), mouseItem = element(mouseSource);
const mouseDrake = dragula([mouseSource], {slideFactorX: 5, slideFactorY: 5});
document.hit = mouseItem;
fire(mouseItem, 'mousedown');
fire(mouseItem, 'mousemove', {clientX: 3, clientY: 3}); assert.equal(mouseDrake.dragging, false);
fire(mouseItem, 'mousemove', {clientX: 20, clientY: 20}); assert.equal(mouseDrake.dragging, true);
assert.equal(document.body.children.filter(e => /gu-mirror/.test(e.className)).length, 1);
fire(mouseItem, 'mouseup', {clientX: 20, clientY: 20});
assert.equal(mouseDrake.dragging, false);
assert.equal(document.body.children.filter(e => /gu-mirror/.test(e.className)).length, 0);
mouseDrake.destroy();
for (const handlers of document.documentElement.listeners.values()) assert.equal(handlers.size, 0);
console.log('DRAGULA_MOUSE_THRESHOLD_CLEANUP_OK');
