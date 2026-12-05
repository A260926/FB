/**
 * 零依赖微型 DOM + vm 引导：加载仓库真实 index.html 与 js/app.js，
 * 供 test/app-dom-smoke.test.js 及调试脚本使用。仅实现 app.js 用到的 DOM 子集。
 */
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const Chem = require('../js/chem-core.js');

const REPO = path.join(__dirname, '..');
const VOID_TAGS = new Set(['input', 'br', 'img', 'meta', 'link', 'hr', 'source', 'area', 'base', 'col', 'embed', 'track', 'wbr']);

class TextNode {
  constructor(text) { this.nodeType = 3; this.textContent = text; this.parentNode = null; }
}

class ClassList {
  constructor(el) { this.el = el; }
  _tokens() { return (this.el.attributes.class || '').split(/\s+/).filter(Boolean); }
  add(...cs) {
    const set = new Set(this._tokens());
    cs.forEach(c => set.add(c));
    this.el.attributes.class = [...set].join(' ');
  }
  remove(...cs) {
    const drop = new Set(cs);
    this.el.attributes.class = this._tokens().filter(t => !drop.has(t)).join(' ');
  }
  toggle(c, force) {
    const has = this.contains(c);
    const want = force === undefined ? !has : !!force;
    if (want) this.add(c); else this.remove(c);
    return want;
  }
  contains(c) { return this._tokens().includes(c); }
}

class DomNode {
  constructor(tagName, ownerDocument) {
    this.nodeType = 1;
    this.tagName = String(tagName || '').toUpperCase();
    this.ownerDocument = ownerDocument;
    this.attributes = {};
    this.children = [];
    this.parentNode = null;
    this._listeners = {};
    this._value = undefined;
    this.style = {}; // app 只写 style.width；真实浏览器为 CSSStyleDeclaration
  }
  get id() { return this.attributes.id || ''; }
  set id(v) { this.attributes.id = String(v); }
  get className() { return this.attributes.class || ''; }
  set className(v) { this.attributes.class = String(v); }
  get classList() { return new ClassList(this); }
  get dataset() {
    const d = {};
    for (const k of Object.keys(this.attributes)) {
      if (k.startsWith('data-')) {
        const key = k.slice(5).replace(/-([a-z])/g, (_, c) => c.toUpperCase());
        d[key] = this.attributes[k];
      }
    }
    return d;
  }
  get value() {
    if (this._value !== undefined) return this._value;
    if (this.tagName === 'SELECT') {
      const opt = this.children.find(o => o.nodeType === 1 && o.tagName === 'OPTION' && o.attributes.selected !== undefined)
        || this.children.find(o => o.nodeType === 1 && o.tagName === 'OPTION');
      return opt ? (opt.attributes.value !== undefined ? opt.attributes.value : opt.textContent) : '';
    }
    if (this.tagName === 'INPUT' || this.tagName === 'TEXTAREA') return this.attributes.value || '';
    return '';
  }
  set value(v) { this._value = String(v); }
  getAttribute(n) { return Object.prototype.hasOwnProperty.call(this.attributes, n) ? this.attributes[n] : null; }
  setAttribute(n, v) { this.attributes[n] = String(v); }
  removeAttribute(n) { delete this.attributes[n]; }
  appendChild(n) {
    if (n.parentNode && n.parentNode.removeChild) n.parentNode.removeChild(n);
    n.parentNode = this;
    this.children.push(n);
    return n;
  }
  removeChild(n) {
    const i = this.children.indexOf(n);
    if (i >= 0) this.children.splice(i, 1);
    n.parentNode = null;
    return n;
  }
  remove() { if (this.parentNode) this.parentNode.removeChild(this); }
  addEventListener(type, fn) { (this._listeners[type] || (this._listeners[type] = [])).push(fn); }
  removeEventListener() {}
  dispatchEvent(ev) {
    if (!ev.target) ev.target = this;
    for (const fn of (this._listeners[ev.type] || []).slice()) fn(ev);
    if (ev.bubbles && this.parentNode && this.parentNode.dispatchEvent) this.parentNode.dispatchEvent(ev);
    return true;
  }
  scrollIntoView() {}
  focus() {}
  get textContent() { return collectText(this); }
  set textContent(t) {
    const tn = new TextNode(String(t));
    tn.parentNode = this;
    this.children = [tn];
  }
  set innerHTML(html) {
    this.children = parseHTML(String(html), this.ownerDocument);
    this.children.forEach(c => { c.parentNode = this; });
  }
  get innerHTML() { return serialize(this); }
  querySelector(sel) { return this.querySelectorAll(sel)[0] || null; }
  querySelectorAll(sel) {
    const out = [];
    walkElements(this, n => { if (n !== this && matchesSelector(n, sel)) out.push(n); });
    return out;
  }
  closest(sel) {
    let n = this;
    while (n) { if (n.nodeType === 1 && matchesSelector(n, sel)) return n; n = n.parentNode; }
    return null;
  }
  matches(sel) { return matchesSelector(this, sel); }
}

class Document extends DomNode {
  constructor() { super('#document', null); this.nodeType = 9; this.readyState = 'complete'; }
  createElement(tag) { return new DomNode(tag, this); }
  createTextNode(t) { return new TextNode(t); }
}

function collectText(n) {
  if (n.nodeType === 3) return n.textContent;
  return (n.children || []).map(collectText).join('');
}
function serialize(n) {
  if (n.nodeType === 3) return n.textContent;
  if (n.tagName === '#document') return n.children.map(serialize).join('');
  const attrs = Object.entries(n.attributes).map(([k, v]) => (v === '' ? ` ${k}` : ` ${k}="${v}"`)).join('');
  const inner = n.children.map(serialize).join('');
  if (VOID_TAGS.has(n.tagName.toLowerCase())) return `<${n.tagName.toLowerCase()}${attrs}>`;
  return `<${n.tagName.toLowerCase()}${attrs}>${inner}</${n.tagName.toLowerCase()}>`;
}
function walkElements(root, cb) {
  for (const c of root.children || []) {
    if (c.nodeType === 1) { cb(c); walkElements(c, cb); }
  }
}

function parseAttrs(str, el) {
  const re = /([a-zA-Z_:][-a-zA-Z0-9_:.]*)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g;
  let m;
  while ((m = re.exec(str))) {
    const name = m[1];
    const val = m[2] !== undefined ? m[2] : (m[3] !== undefined ? m[3] : (m[4] !== undefined ? m[4] : ''));
    el.attributes[name] = val;
  }
}

function parseHTML(html, doc) {
  const top = [];
  const stack = [];
  const tagRe = /<\/?[a-zA-Z][^>]*>/g;
  let last = 0;
  let m;
  const parent = () => stack[stack.length - 1] || null;
  while ((m = tagRe.exec(html))) {
    if (m.index > last) {
      const text = html.slice(last, m.index);
      if (text.trim() && parent()) {
        const tn = new TextNode(text);
        tn.parentNode = parent();
        parent().children.push(tn);
      }
    }
    const token = m[0];
    if (token.startsWith('</')) {
      const name = token.slice(2, -1).trim().toLowerCase();
      for (let k = stack.length - 1; k >= 0; k--) {
        if (stack[k].tagName === name.toUpperCase()) { stack.length = k; break; }
      }
    } else {
      const selfClose = token.endsWith('/>');
      const inner = token.slice(1, selfClose ? -2 : -1);
      const nameM = inner.match(/^[a-zA-Z0-9-]+/);
      const tag = nameM ? nameM[0].toLowerCase() : 'div';
      const el = new DomNode(tag, doc);
      parseAttrs(inner.slice(nameM ? nameM[0].length : 0), el);
      const p = parent();
      if (p) p.children.push(el); else top.push(el);
      el.parentNode = p;
      if (!selfClose && !VOID_TAGS.has(tag)) stack.push(el);
    }
    last = tagRe.lastIndex;
  }
  return top;
}

function matchAttr(el, name, op, value) {
  if (!(name in el.attributes)) return false;
  if (op === undefined || op === '=') return value === undefined || el.attributes[name] === value;
  return true;
}

function matchSimple(el, compound) {
  const re = /([.#]?[A-Za-z_][\w-]*|\[[^\]]+\])/g;
  let tm;
  const tokens = [];
  while ((tm = re.exec(compound))) tokens.push(tm[1]);
  for (const tok of tokens) {
    if (tok[0] === '#') {
      if (el.attributes.id !== tok.slice(1)) return false;
    } else if (tok[0] === '.') {
      if (!(el.attributes.class || '').split(/\s+/).includes(tok.slice(1))) return false;
    } else if (tok[0] === '[') {
      const body = tok.slice(1, -1);
      const am = body.match(/^([\w-]+)\s*(?:(=)\s*(?:"([^"]*)"|'([^']*)'|([^\]]+)))?$/);
      if (!am) return false;
      const val = am[3] !== undefined ? am[3] : (am[4] !== undefined ? am[4] : am[5]);
      if (!matchAttr(el, am[1], am[2], val)) return false;
    } else if (el.tagName !== tok.toUpperCase()) {
      return false;
    }
  }
  return true;
}

function parseSelector(sel) {
  // 切出复合选择器与组合符（空格=后代，>=子代）
  const tokens = sel.trim().split(/\s*([ >])\s*/).filter(t => t !== '');
  const seq = [];
  let comb = ' ';
  for (const t of tokens) {
    if (t === '>' || t === ' ') { comb = t === '>' ? '>' : ' '; continue; }
    seq.push({ compound: t, combBefore: comb });
    comb = ' ';
  }
  return seq;
}

function matchesSelector(el, sel) {
  const seq = parseSelector(sel);
  if (seq.length === 0) return false;
  let node = el;
  for (let k = seq.length - 1; k >= 0; k--) {
    if (!node || node.nodeType !== 1 || !matchSimple(node, seq[k].compound)) return false;
    if (k === 0) break;
    const comb = seq[k].combBefore; // seq[k-1] 与 seq[k] 之间的组合符
    node = node.parentNode;
    if (comb === '>') {
      if (!node || node.nodeType !== 1 || !matchSimple(node, seq[k - 1].compound)) return false;
    } else {
      while (node && node.nodeType === 1 && !matchSimple(node, seq[k - 1].compound)) node = node.parentNode;
      if (!node) return false;
    }
  }
  return true;
}

function boot() {
  const doc = new Document();
  const indexHTML = fs.readFileSync(path.join(REPO, 'index.html'), 'utf8');
  doc.innerHTML = indexHTML;
  const alertMsgs = [];
  const sandbox = {
    console,
    alert: msg => alertMsgs.push(String(msg)),
    document: doc,
    window: null
  };
  sandbox.window = { ChemCore: Chem };
  vm.createContext(sandbox);
  const appSource = fs.readFileSync(path.join(REPO, 'js', 'app.js'), 'utf8');
  vm.runInContext(appSource, sandbox, { filename: 'js/app.js' });
  return {
    doc, alertMsgs,
    $: sel => doc.querySelector(sel),
    $$: sel => doc.querySelectorAll(sel),
    click: el => el && el.dispatchEvent({ type: 'click', bubbles: true }),
    setValue: (el, v) => { el.value = v; }
  };
}

function text(el) { return el ? el.textContent.replace(/\s+/g, ' ').trim() : null; }

module.exports = { boot, text, Chem };
