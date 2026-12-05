/* 轻量 DOM 桩：只实现 UI 用到的 API，用来在 Node 中冒烟测试离线页面。 */

class ClassList {
  constructor() { this._set = new Set(); }
  add(...c) { c.forEach((x) => this._set.add(x)); }
  remove(...c) { c.forEach((x) => this._set.delete(x)); }
  contains(c) { return this._set.has(c); }
  toggle(c, force) {
    const on = force === undefined ? !this._set.has(c) : Boolean(force);
    if (on) this._set.add(c); else this._set.delete(c);
    return on;
  }
  toString() { return [...this._set].join(' '); }
}

class FakeElement {
  constructor(tagName, id = null) {
    this.tagName = tagName.toUpperCase();
    this.id = id;
    this._attrs = new Map();
    this.dataset = {};
    this.style = {};
    this.classList = new ClassList();
    this.children = [];
    this.parentNode = null;
    this._innerHTML = '';
    this.textContent = '';
    this.value = '';
    this.max = '';
    this.checked = false;
    this.disabled = false;
    this.listeners = new Map();
  }

  setAttribute(name, value) { this._attrs.set(name, String(value)); }
  getAttribute(name) { return this._attrs.has(name) ? this._attrs.get(name) : null; }

  addEventListener(type, fn) {
    if (!this.listeners.has(type)) this.listeners.set(type, []);
    this.listeners.get(type).push(fn);
  }

  dispatch(type, event = {}) {
    for (const fn of this.listeners.get(type) || []) fn({ target: this, ...event });
  }

  click() { this.dispatch('click'); }

  appendChild(child) {
    child.parentNode = this;
    this.children.push(child);
    return child;
  }

  remove() {
    if (this.parentNode) {
      this.parentNode.children = this.parentNode.children.filter((c) => c !== this);
    }
  }

  set innerHTML(html) {
    this._innerHTML = String(html);
    // 与真实 DOM 一样：重设 innerHTML 会替换子树，旧节点上的监听不再属于新树。
    this._nodeCache = new Map();
  }
  get innerHTML() { return this._innerHTML; }

  /* 用正则在 innerHTML 中找带有指定属性/类的节点，返回带属性的桩节点。
   * 相同 HTML + 选择器返回同一批对象，保证事件监听在后续查询中仍指向它们。 */
  querySelectorAll(selector) {
    if (!this._nodeCache) this._nodeCache = new Map();
    const cacheKey = selector + '\u0000' + this._innerHTML;
    if (this._nodeCache.has(cacheKey)) return this._nodeCache.get(cacheKey);
    const out = [];
    let tag = '[a-zA-Z0-9-]+';
    const dataMatch = selector.match(/\[data-([a-z-]+)\]/);
    const classMatch = selector.match(/\.([a-zA-Z0-9_-]+)/);
    if (selector.startsWith('button')) tag = 'button';
    if (selector.startsWith('circle')) tag = 'circle';
    const re = new RegExp(`<(${tag})([^>]*)>`, 'gi');
    let m;
    while ((m = re.exec(this._innerHTML))) {
      // 只取同一 HTML 标签内的属性（跳过尾部的自定义子元素标签）。
      const attrs = m[2].split('<')[0];
      if (dataMatch && !new RegExp(`data-${dataMatch[1]}="[^"]*"`).test(attrs)) continue;
      if (classMatch && !new RegExp(`class="[^"]*\\b${classMatch[1]}\\b[^"]*"`).test(attrs)) continue;
      const node = new FakeElement(m[1]);
      for (const am of attrs.matchAll(/([a-zA-Z0-9:-]+)="([^"]*)"/g)) {
        node.setAttribute(am[1], am[2]);
      }
      out.push(node);
    }
    this._nodeCache.set(cacheKey, out);
    return out;
  }

  querySelector(selector) {
    return this.querySelectorAll(selector)[0] || null;
  }

  focus() {}
  setPointerCapture() {}
}

class FakeSVGElement extends FakeElement {
  createSVGPoint() {
    return {
      x: 0, y: 0,
      matrixTransform() { return { x: this.x, y: this.y }; },
    };
  }
  getScreenCTM() { return { inverse: () => ({}) }; }
}

export function installDom(htmlSource) {
  const byId = new Map();
  const doc = {
    body: new FakeElement('body'),
    documentElement: new FakeElement('html'),
    getElementById(id) { return byId.get(id) || null; },
    createElement(tag) { return new FakeElement(tag); },
  };

  // 从 app.html 建立所有 id 对应的元素，并按标签猜测类型。
  for (const m of htmlSource.matchAll(/<([a-zA-Z0-9]+)([^>]*\sid="([^"]+)"[^>]*)>/g)) {
    const tag = m[1];
    const id = m[3];
    const isSvgHost = id === 'stage';
    byId.set(id, isSvgHost ? new FakeSVGElement('div', id) : new FakeElement(tag, id));
  }

  // input 的 max / value 初值
  for (const [id, el] of byId) {
    if (el.tagName === 'INPUT') {
      const m = htmlSource.match(new RegExp(`<input[^>]*id="${id}"[^>]*>`));
      if (m) {
        const v = m[0].match(/value="([^"]*)"/);
        const max = m[0].match(/max="([^"]*)"/);
        if (v) el.value = v[1];
        if (max) el.max = max[1];
        el.checked = /\bchecked\b/.test(m[0]);
      }
    }
  }

  const store = new Map();
  const localStorage = {
    getItem: (k) => (store.has(k) ? store.get(k) : null),
    setItem: (k, v) => store.set(k, String(v)),
    removeItem: (k) => store.delete(k),
  };

  const windowStub = {
    addEventListener() {},
    removeEventListener() {},
    localStorage,
  };

  globalThis.document = doc;
  globalThis.window = windowStub;
  globalThis.localStorage = localStorage;
  globalThis.confirm = () => true;
  globalThis.FileReader = class {};
  globalThis.Blob = class {};
  globalThis.URL = { createObjectURL: () => 'blob:x', revokeObjectURL() {} };

  return { document: doc, byId, localStorage };
}
