// 极小 DOM 桩：仅用于在 Node 中启动 src/ui/app.mjs 并驱动其事件路径。
// 不模拟 HTML 解析；innerHTML 只保存字符串供断言，querySelector 按选择器返回
// 持久化桩元素，使模块在顶层注册的事件监听器可以被测试触发。

class ClassList {
  constructor(el) { this.el = el; this.set = new Set(); }
  add(...c) { c.forEach((x) => this.set.add(x)); }
  remove(...c) { c.forEach((x) => this.set.delete(x)); }
  toggle(c, force) {
    const has = this.set.has(c);
    const on = force === undefined ? !has : force;
    if (on) this.set.add(c); else this.set.delete(c);
    return on;
  }
  contains(c) { return this.set.has(c); }
}

export class StubElement {
  constructor(tag = 'div') {
    this.tagName = tag.toUpperCase();
    this.classList = new ClassList(this);
    this.dataset = {};
    this.style = {};
    this._listeners = new Map();
    this._innerHTML = '';
    this.textContent = '';
    this.value = '';
    this.hidden = false;
    this.disabled = false;
    this.checked = false;
    this.options = [];
  }
  get innerHTML() { return this._innerHTML; }
  set innerHTML(v) { this._innerHTML = String(v); }
  addEventListener(type, fn) {
    if (!this._listeners.has(type)) this._listeners.set(type, []);
    this._listeners.get(type).push(fn);
  }
  // 动态渲染的按钮每次 innerHTML 重建后都会重新绑定；测试只触发最后一个。
  lastListener(type) {
    const arr = this._listeners.get(type);
    return arr && arr.length ? arr[arr.length - 1] : null;
  }
  dispatchLast(type, event = {}) {
    const fn = this.lastListener(type);
    if (!fn) throw new Error(`桩元素 ${this.tagName} 上没有 ${type} 监听器`);
    return fn.call(this, event);
  }
  add() { /* select.add(option) 无操作 */ }
  appendChild() {}
  scrollIntoView() {}
  querySelector() { return globalThis.__dom.querySelector('div'); }
  querySelectorAll() { return []; }
}

class StubDocument {
  constructor() { this.registry = new Map(); }
  querySelector(sel) {
    if (!this.registry.has(sel)) this.registry.set(sel, new StubElement('div'));
    return this.registry.get(sel);
  }
  querySelectorAll() { return []; }
  createElement(tag) { return new StubElement(tag); }
}

export function installDomStub() {
  const doc = new StubDocument();
  globalThis.document = doc;
  globalThis.Option = class Option {
    constructor(text = '', value = '') { this.text = text; this.value = value; }
  };
  globalThis.alert = (msg) => { globalThis.__lastAlert = msg; };
  globalThis.__dom = doc;
  return doc;
}

export function clickSelector(sel, event = {}) {
  const el = globalThis.__dom.registry.get(sel);
  if (!el) throw new Error(`选择器 ${sel} 未被 app 访问过`);
  return el.dispatchLast('click', event);
}

/** 构造委托事件：e.target.closest(selector) 返回给定伪按钮或 null。 */
export function delegatedClick(selector, fakeBtn) {
  return {
    target: {
      closest: (sel) => (sel === selector ? fakeBtn : null),
    },
  };
}
