import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';
// Deliberately limited DOM adapter: tests existing clone/state/submission logic.
// No measurements, browser default actions or pagination are simulated.
const trace = [], timers = [];
class Node extends EventTarget {
  constructor(tag, owner) {
    super(); this.tagName = tag.toUpperCase(); this.ownerDocument = owner;
    this.nodeType = 1; this.childNodes = []; this.style = {}; this.id = '';
    this.value = ''; this.attrs = {}; this.drawn = [];
  }
  appendChild(node) { this.childNodes.push(node); node.parentNode = this; return node; }
  insertBefore(node, before) {
    const i = this.childNodes.indexOf(before);
    this.childNodes.splice(i < 0 ? this.childNodes.length : i, 0, node);
    node.parentNode = this; return node;
  }
  removeChild(node) { this.childNodes.splice(this.childNodes.indexOf(node), 1); node.parentNode = null; }
  remove() { this.parentNode?.removeChild(this); }
  setAttribute(k, v) { this.attrs[k] = v; if (k === 'id') this.id = v; }
  cloneNode() { const node = new Node(this.tagName, this.ownerDocument); node.id = this.id; return node; }
  getContext() { return { drawImage: (...args) => this.drawn.push(args) }; }
  getElementsByTagName(tag) {
    return this.childNodes.flatMap(c => [ ...(c.tagName === tag.toUpperCase() ? [c] : []), ...c.getElementsByTagName(tag) ]);
  }
  focus() { trace.push('focus-frame'); }
}
class Doc {
  constructor() {
    this.body = new Node('body', this); this.head = new Node('head', this);
    this.defaultView = { getComputedStyle() {
      const s = ['width', 'color', 'margin'];
      s.getPropertyValue = key => ({ width: '80px', color: 'red', margin: '4px' }[key]);
      return s;
    } };
  }
  createElement(tag) {
    const node = new Node(tag, this);
    if (tag === 'iframe') {
      const doc = new Doc();
      node.contentWindow = { document: doc, print() { trace.push('print'); } };
    }
    return node;
  }
  createTextNode(text) { const n = new Node('#text', this); n.nodeType = 3; n.textContent = text; return n; }
  getElementById(id) {
    const walk = n => n.id === id ? n : n.childNodes.map(walk).find(Boolean);
    return walk(this.body) || walk(this.head);
  }
  getElementsByTagName(tag) {
    if (tag === 'body') return [this.body];
    return [...this.head.getElementsByTagName(tag), ...this.body.getElementsByTagName(tag)];
  }
}
const document = new Doc();
const window = new EventTarget();
Object.assign(window, { chrome: {}, location: { href: 'https://example.invalid/' }, HTMLElement: Node });
const context = vm.createContext({ document, window, HTMLElement: Node,
  navigator: { userAgent: 'Chrome' }, console,
  setTimeout: (fn, ms) => { timers.push(fn); trace.push('timer:' + ms); }, clearTimeout() {},
  Promise, Event, Array, Blob, URL
});
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const cache = new Map();
function moduleAt(filename) {
  if (cache.has(filename)) return cache.get(filename);
  const mod = new vm.SourceTextModule(fs.readFileSync(filename, 'utf8'), { context, identifier: filename });
  cache.set(filename, mod); return mod;
}
const entry = moduleAt(path.join(root, 'src/js/init.js'));
await entry.link((specifier, importer) => {
  assert.ok(specifier.startsWith('.'), 'unexpected package import ' + specifier);
  let filename = path.resolve(path.dirname(importer.identifier), specifier);
  if (!path.extname(filename)) filename += '.js';
  return moduleAt(filename);
});
await entry.evaluate();
const Init = entry.namespace.default;
const source = document.createElement('section'); source.id = 'original';
const selected = document.createElement('select'); selected.value = 'current';
const canvas = document.createElement('canvas');
const skipped = document.createElement('div'); skipped.id = 'skip';
source.appendChild(selected); source.appendChild(canvas); source.appendChild(skipped);
document.body.appendChild(source);
let closed = 0;
Init.init({ printable: 'original', type: 'html', frameId: 'baseline-frame',
  ignoreElements: ['skip'], targetStyle: ['width'], targetStyles: [],
  onPrintDialogClose() { closed++; }
});
const iframe = document.getElementById('baseline-frame');
assert.ok(iframe); assert.match(iframe.srcdoc, /<title>Document<\/title>/);
assert.equal(trace.includes('print'), false);
iframe.onload();
const clone = iframe.contentWindow.document.body.childNodes[0];
assert.notEqual(clone, source); assert.equal(clone.childNodes.length, 2);
assert.equal(clone.childNodes[0].value, 'current');
assert.equal(clone.childNodes[1].drawn.length, 1);
assert.equal(clone.childNodes[1].drawn[0][0], canvas);
assert.match(clone.attrs.style, /width:80px;/);
assert.doesNotMatch(clone.attrs.style, /color:red/);
assert.equal(source.childNodes.length, 3); assert.equal(selected.value, 'current');
console.log('HTML_CLONE_PRODUCTION_OK select=current canvas=1 ignored=1 source-children=3');
assert.equal(trace.includes('print'), false);
assert.ok(trace.includes('focus-frame'));
while (timers.length) timers.shift()();
assert.equal(trace.filter(x => x === 'print').length, 1);
console.log('IFRAME_PRODUCTION_OK print-calls=1 after-onload=1');
window.dispatchEvent(new Event('focus'));
assert.equal(closed, 1); assert.equal(document.getElementById('baseline-frame'), undefined);
window.dispatchEvent(new Event('focus')); assert.equal(closed, 1);
console.log('PRINT_CLEANUP_PRODUCTION_OK callback=1 iframe-removed=1');
assert.throws(() => Init.init({printable: 'original', type: 'invalid'}), /Invalid print type/);
console.log('CHECK_CURRENT_OK cases=4');
