'use strict';
const assert = require('node:assert/strict');
const domino = require('../vendor/domino');
const window = domino.createWindow('<html><body></body></html>');
global.window = window;
global.document = window.document;
const {init, h, attachTo, eventListenersModule, propsModule} = require('../.task-build/index.js');
const patch = init([eventListenersModule, propsModule]);
const doc = window.document;
const mount = doc.createElement('div');
const target = doc.createElement('aside');
doc.body.appendChild(mount);
doc.body.appendChild(target);
let clicks = 0;
let view = patch(mount, h('div', [
  h('span', {key: 'a'}, 'A'),
  attachTo(target, h('button', {key: 'panel', on: {click: () => {clicks += 1;}}}, 'Edit'))
]));
assert.equal(target.children.length, 1);
const real = target.firstChild;
assert.equal(real.textContent, 'Edit');
real.dispatchEvent(new window.Event('click', {bubbles: true}));
assert.equal(clicks, 1);
view = patch(view, h('div', [
  h('span', {key: 'a'}, 'A'),
  attachTo(target, h('button', {key: 'panel', on: {click: () => {clicks += 10;}}}, 'Save')),
  h('b', {key: 'b'}, 'B')
]));
assert.equal(target.firstChild, real);
assert.equal(real.textContent, 'Save');
assert.equal(view.elm.children.length, 3);
real.dispatchEvent(new window.Event('click', {bubbles: true}));
assert.equal(clicks, 11);
const logicalCount = view.elm.children.length;
view = patch(view, h('div', [h('span', {key: 'a'}, 'A')]));
assert.equal(target.children.length, 0);
real.dispatchEvent(new window.Event('click', {bubbles: true}));
assert.equal(clicks, 11);
assert.equal(view.elm.children.length, 1);
console.log(`BASELINE panels=1 logical_before=${logicalCount} clicks=${clicks} target_after=${target.children.length}`);
