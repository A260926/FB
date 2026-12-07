'use strict';
const {createRequire} = require('node:module');
const vm = require('node:vm');
const fs = require('node:fs');
const path = require('node:path');
const {pathToFileURL} = require('node:url');
let sequence = 0;
function browser(initial = '/') {
  const events = new Map();
  const document = {title: 'fixture', readyState: 'complete',
    addEventListener() {}, removeEventListener() {}};
  const window = {document, location: new URL(initial, 'http://app.test'),
    addEventListener(name, fn) {if (!events.has(name)) events.set(name, new Set()); events.get(name).add(fn);},
    removeEventListener(name, fn) {events.get(name)?.delete(fn);}};
  const entries = [{url: window.location.href, state: null}];
  let cursor = 0;
  const update = (state, url, replace) => {
    const entry = {url: new URL(url, window.location).href, state: structuredClone(state)};
    if (replace) entries[cursor] = entry;
    else {entries.splice(cursor + 1); entries.push(entry); cursor++;}
    window.location = new URL(entry.url);
  };
  window.history = {
    get state() {return structuredClone(entries[cursor].state);},
    get length() {return entries.length;},
    pushState(state, title, url) {update(state, url, false);},
    replaceState(state, title, url) {update(state, url, true);},
    go(delta) {
      if (cursor + delta < 0 || cursor + delta >= entries.length) return;
      cursor += delta; window.location = new URL(entries[cursor].url);
      for (const fn of events.get('popstate') || []) fn({state: this.state});
    },
    back() {this.go(-1);}
  };
  return {window, document, entries, events, get cursor() {return cursor;}};
}
async function load(entry) {
  const b = browser();
  const file = path.resolve(__dirname, '..', entry);
  let page;
  if (entry.endsWith('.mjs')) {
    const previous = ['window', 'document', 'history'].map(k => [k, Object.getOwnPropertyDescriptor(globalThis, k)]);
    Object.assign(globalThis, {window: b.window, document: b.document, history: b.window.history});
    try {page = (await import(pathToFileURL(file).href + '?baseline=' + sequence++)).default;}
    finally {for (const [k, desc] of previous) {if (desc) Object.defineProperty(globalThis, k, desc); else delete globalThis[k];}}
  } else {
    const module = {exports: {}};
    const sandbox = {window: b.window, document: b.document, history: b.window.history,
      module, exports: module.exports, require: createRequire(file), URL, AbortController,
      setTimeout, clearTimeout, console, process};
    vm.runInNewContext(fs.readFileSync(file, 'utf8'), sandbox, {filename: file});
    page = module.exports;
  }
  page.configure({window: b.window, click: false});
  return {page, ...b};
}
module.exports = {browser, load};
