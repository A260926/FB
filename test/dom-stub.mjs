/* A deliberately small DOM shim used by test/ui-boot.test.mjs.
 *
 * It is not a browser and does not attempt to be one. It implements just
 * enough of Element / Canvas / EventTarget semantics for src/ui.js to boot,
 * render (with a no-op 2D context) and route clicks through its handlers.
 */

class ClassList {
  constructor(element) { this.element = element; this.set = new Set(); }
  add(...names) { for (const n of names) this.set.add(n); this.element._syncClassName(); }
  remove(...names) { for (const n of names) this.set.delete(n); this.element._syncClassName(); }
  contains(name) { return this.set.has(name); }
  toggle(name, force) {
    const want = force === undefined ? !this.set.has(name) : force;
    if (want) this.set.add(name); else this.set.delete(name);
    this.element._syncClassName();
    return want;
  }
}

class EventTargetStub {
  constructor() { this.listeners = new Map(); }
  addEventListener(type, fn) {
    if (!this.listeners.has(type)) this.listeners.set(type, []);
    this.listeners.get(type).push(fn);
  }
  removeEventListener(type, fn) {
    const list = this.listeners.get(type) ?? [];
    const i = list.indexOf(fn);
    if (i >= 0) list.splice(i, 1);
  }
  dispatch(event) {
    event.target ??= this;
    event.currentTarget = this;
    event.preventDefault ??= () => { event.defaultPrevented = true; };
    for (const fn of this.listeners.get(event.type) ?? []) fn(event);
    return event;
  }
  click() { return this.dispatch({ type: 'click', clientX: 0, clientY: 0, button: 0 }); }
}

class Node extends EventTargetStub {
  constructor(tagName) {
    super();
    this.tagName = tagName.toUpperCase();
    this.children = [];
    this.parentNode = null;
    this.classList = new ClassList(this);
    this.attributes = new Map();
    this.dataset = {};
    this.style = {};
    this.className = '';
    this._text = '';
    this.value = '';
  }
  get textContent() { return this._text + this.children.map(c => c.textContent).join(''); }
  set textContent(value) { this._text = String(value); this.children = []; }
  get childNodes() { return this.children; }
  appendChild(child) { child.parentNode = this; this.children.push(child); return child; }
  append(...nodes) { for (const n of nodes) this.appendChild(typeof n === 'string' ? textNode(n) : n); }
  replaceChildren(...nodes) { this.children = []; this._text = ''; this.append(...nodes); }
  setAttribute(name, value) {
    this.attributes.set(name, String(value));
    if (name === 'class') {
      this.className = String(value);
      this.classList.set = new Set(String(value).split(/\s+/).filter(Boolean));
    }
  }
  getAttribute(name) { return this.attributes.has(name) ? this.attributes.get(name) : null; }
  removeAttribute(name) { this.attributes.delete(name); }
  querySelector(selector) {
    // supports only [attr] and #id lookups, plus .class
    if (selector.startsWith('#')) return this.#find(node => node.id === selector.slice(1));
    if (selector.startsWith('.')) return this.#find(node => node.classList.contains(selector.slice(1)));
    if (selector.startsWith('[')) {
      const m = selector.match(/^\[([^\]=]+)(?:="([^"]*)")?\]$/);
      if (m) return this.#find(node => node.attributes.has(m[1]) &&
        (m[2] === undefined || node.getAttribute(m[1]) === m[2]));
    }
    return null;
  }
  querySelectorAll(selector) {
    const result = [];
    this.#walk(node => {
      if (selector.startsWith('[')) {
        const m = selector.match(/^\[([^\]=]+)(?:="([^"]*)")?\]$/);
        if (m && node.attributes.has(m[1]) && (m[2] === undefined || node.getAttribute(m[1]) === m[2])) result.push(node);
      } else if (selector.startsWith('.')) {
        if (node.classList.contains(selector.slice(1))) result.push(node);
      }
    });
    return result;
  }
  #walk(fn) {
    for (const child of this.children) {
      fn(child);
      child.#walk?.(fn);
    }
  }
  #find(fn) {
    let found = null;
    this.#walk(node => { if (!found && fn(node)) found = node; });
    return found;
  }
  get id() { return this.attributes.get('id') ?? ''; }
  set id(v) { this.setAttribute('id', v); }
  get className() { return this._className ?? [...this.classList?.set ?? []].join(' '); }
  set className(value) {
    // Keep direct className writes in sync with the classList used by code.
    this._className = String(value);
    if (this.classList) this.classList.set = new Set(String(value).split(/\s+/).filter(Boolean));
  }
  _syncClassName() { this._className = [...this.classList.set].join(' '); }
  getBoundingClientRect() { return { left: 0, top: 0, width: 800, height: Number(this.attributes.get('height') ?? 300), right: 800, bottom: 300 }; }
  get clientWidth() { return 800; }
  get clientHeight() { return Number(this.attributes.get('height') ?? 300); }
  getContext() { this._ctx ??= new ContextStub(); return this._ctx; }
  getScreenCTM() { return { inverse: () => ({}) }; }
}

class ContextStub {
  constructor() { this.ops = []; }
  setTransform() {}
  clearRect() {}
  fillRect() {}
  beginPath() {}
  moveTo() {}
  lineTo() {}
  stroke() {}
  fill() {}
  arc() {}
  fillText(text) { this.ops.push(text); }
}

function textNode(text) {
  const node = new Node('#text');
  node._text = String(text);
  return node;
}

class DocumentStub extends EventTargetStub {
  constructor() {
    super();
    this.documentElement = new Node('html');
    this.body = new Node('body');
    this.documentElement.appendChild(this.body);
    this._byId = new Map();
    this.activeElement = this.body;
  }
  createElement(tag) { return new Node(tag); }
  createElementNS(_ns, tag) { return new Node(tag); }
  getElementById(id) { return this._byId.get(id) ?? this.body.querySelector('#' + id); }
  querySelector(selector) { return this.body.querySelector(selector); }
  querySelectorAll(selector) { return this.body.querySelectorAll(selector); }
  register(node) { if (node.id) this._byId.set(node.id, node); }
}

class DOMPointStub {
  constructor(x, y) { this.x = x; this.y = y; }
  matrixTransform() { return this; }
}

export function installDom() {
  const document = new DocumentStub();
  const window = new EventTargetStub();
  window.devicePixelRatio = 1;
  window.setInterval = (fn, ms) => setInterval(fn, ms);
  window.clearInterval = id => clearInterval(id);
  window.requestAnimationFrame = fn => setTimeout(fn, 0);
  window.FileReader = class { readAsText() {} };
  window.Blob = class {};
  window.URL = Object.assign(class {}, { createObjectURL: () => 'blob:', revokeObjectURL: () => {} });
  globalThis.document = document;
  globalThis.window = window;
  globalThis.DOMPoint = DOMPointStub;
  globalThis.FileReader = window.FileReader;
  globalThis.Blob = window.Blob;
  return { document, window };
}

/** Build the element tree the real page provides, by id. */
export function createPage(document) {
  const add = id => {
    const node = new Node('div');
    node.id = id;
    document.body.appendChild(node);
    document.register(node);
    return node;
  };
  const ids = [
    'exampleSelect', 'btnLoadExample', 'btnStep', 'btnRun', 'btnRunAll', 'btnReset',
    'btnSave', 'btnLoad', 'btnVerify', 'fileInput', 'statusBar', 'statusPill', 'statusText',
    'timeText', 'sourceList', 'inspector', 'inspectorPanel', 'scriptInput', 'btnApplyScript',
    'btnClearScript', 'pulseList', 'schematic', 'wireHint', 'waveCanvas', 'waveInfo',
    'zoomRange', 'traceMeta', 'traceBody', 'eventLog', 'btnUndoSwitch',
  ];
  for (const id of ids) add(id);
  document.getElementById('schematic').tagName = 'svg';
  const canvas = document.getElementById('waveCanvas');
  canvas.setAttribute('height', '300');
  const select = document.getElementById('exampleSelect');
  select.tagName = 'select';
  select.value = 'staticHazard';
  const script = document.getElementById('scriptInput');
  script.tagName = 'textarea';
  const zoom = document.getElementById('zoomRange');
  zoom.tagName = 'input';
  zoom.value = '1';
  // palette buttons, as rendered by index.html
  for (const kind of ['AND', 'OR', 'NOT', 'XOR', 'NAND', 'NOR']) {
    const btn = new Node('button');
    btn.setAttribute('data-add-gate', kind);
    document.body.appendChild(btn);
  }
  const srcBtn = new Node('button');
  srcBtn.setAttribute('data-add-source', 'switch');
  document.body.appendChild(srcBtn);
}

