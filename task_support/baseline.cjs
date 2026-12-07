'use strict';
const assert = require('node:assert/strict');
const path = require('node:path');
const {pathToFileURL} = require('node:url');
const {install} = require('./dom.cjs');
(async () => {
  const {document, window, frames} = install();
  globalThis.document = document; globalThis.window = window;
  const {default: HyperList} = await import(pathToFileURL(path.resolve(__dirname, '../lib/index.js')).href);
  function container(height) {const el = document.createElement('div'); el.clientHeight = height; document.body.appendChild(el); return el;}
  const el = container(100);
  const generated = [];
  const list = HyperList.create(el, {height: 100, total: 100, itemHeight: 20, generate(i) {
    generated.push(i); const row = document.createElement('div'); row.innerHTML = String(i); row.index = i; return row;
  }});
  assert.equal(list._scroller.style.height, '2000px');
  assert.equal(el.childNodes.length, 16); // one spacer and three viewports of rows
  assert.deepEqual(el.children.slice(1).map(row => row.index), Array.from({length: 15}, (_, i) => i));
  const initialCalls = generated.length;
  el.scrollTop = 500;
  const [frameId, frame] = [...frames.entries()][0]; frames.delete(frameId); frame();
  assert.equal(list._getScrollPosition(), 500);
  assert.ok(el.children.some(row => row.index === 25));
  assert.equal(el.children.find(row => row.index === 25).style.top, '500px');
  assert.ok(generated.length - initialCalls <= 15);
  list.destroy(); assert.equal(frames.size, 0);
  console.log('HYPERLIST_SOURCE_WINDOW_SCROLL_OK');

  const variableEl = container(10); let heights = [10, 20, 30];
  const config = () => ({height: 10, total: heights.length, itemHeight: heights, generate(i) {
    const row = document.createElement('div'); row.innerHTML = String(i); return row;
  }});
  const variable = new HyperList(variableEl, config());
  assert.deepEqual(variableEl.children.slice(1).map(row => row.style.top), ['0px', '10px', '30px']);
  assert.equal(variable._scroller.style.height, '60px');
  heights = [15, 5, 10, 20]; variable.refresh(variableEl, config());
  assert.deepEqual(variableEl.children.slice(1).map(row => row.style.top), ['0px', '15px', '20px', '30px']);
  assert.equal(variable._scroller.style.height, '50px');
  variable.destroy(); assert.equal(frames.size, 0);
  console.log('HYPERLIST_HEIGHT_ARRAY_REFRESH_OK');

  const dynamicEl = container(10);
  const dynamic = new HyperList(dynamicEl, {height: 10, total: 3, itemHeight: 1, generate(i) {
    return {element: document.createElement('div'), height: [10, 20, 30][i]};
  }});
  assert.deepEqual(dynamicEl.children.slice(1).map(row => row.style.top), ['0px', '10px', '30px']);
  assert.equal(dynamic._scroller.style.height, '60px');
  dynamic.destroy(); assert.equal(frames.size, 0);
  console.log('HYPERLIST_GENERATOR_HEIGHT_OK');

  const warnings = []; const originalWarn = console.warn;
  console.warn = text => warnings.push(text);
  let long;
  try {
    long = new HyperList(container(100), {height: 100, total: 2000, itemHeight: 10000, generate() {return document.createElement('div');}});
    assert.equal(long._maxElementHeight, 10000000); // shim's declared measurement ceiling
    assert.equal(warnings.length, 1);
    assert.ok(warnings[0].includes('maximum element height'));
    assert.equal(long._scroller.style.height, '20000000px'); // current source warns; does not cap
  } finally {console.warn = originalWarn; long?.destroy();}
  assert.equal(frames.size, 0);
  console.log('HYPERLIST_EXISTING_CAP_WARNING_ONLY_OK');
})().catch(error => {console.error(error); process.exitCode = 1;});
