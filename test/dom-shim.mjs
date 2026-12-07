/**
 * 极简 DOM 垫片：只覆盖 public/app.js 实际用到的 API，用于在 Node 中真实执行
 * 页面初始化、装配、反查与导出按钮回调，捕捉运行时类型错误。
 * 这不是完整浏览器实现。
 */

class ClassList {
  constructor(node) {
    this.node = node;
  }
  _list() {
    return new Set(String(this.node.className || '').split(/\s+/).filter(Boolean));
  }
  _write(set) {
    this.node.className = [...set].join(' ');
  }
  add(...names) {
    const set = this._list();
    for (const name of names) set.add(name);
    this._write(set);
  }
  remove(...names) {
    const set = this._list();
    for (const name of names) set.delete(name);
    this._write(set);
  }
  contains(name) {
    return this._list().has(name);
  }
}

class DomNode {
  constructor(tagName = 'DIV') {
    this.tagName = tagName.toUpperCase();
    this.children = [];
    this.attributes = {};
    this.listeners = {};
    this.dataset = {};
    this.style = {};
    this.classList = new ClassList(this);
    this._className = '';
    this._textContent = '';
    this.value = '';
    this.disabled = false;
    this.parentNode = null;
    this.ownerDocument = null;
  }
  get className() {
    return this._className;
  }
  set className(value) {
    this._className = String(value);
  }
  get textContent() {
    if (this._textContent) return this._textContent;
    return this.children
      .map((child) => (typeof child === 'string' ? child : child.textContent))
      .join('');
  }
  set textContent(value) {
    this.children = [];
    this._textContent = String(value);
  }
  append(...items) {
    for (const item of items) {
      if (item === null || item === undefined) continue;
      if (typeof item === 'string') {
        this.children.push(item);
      } else {
        item.parentNode = this;
        this.children.push(item);
      }
    }
  }
  appendChild(item) {
    this.append(item);
    return item;
  }
  replaceChildren(...items) {
    this.children = [];
    this._textContent = '';
    this.append(...items);
  }
  setAttribute(name, value) {
    this.attributes[name] = String(value);
    if (name.startsWith('data-')) {
      const key = name
        .slice(5)
        .replace(/-([a-z])/g, (_, letter) => letter.toUpperCase());
      this.dataset[key] = String(value);
    }
    if (name === 'id') this.id = String(value);
    if (name === 'disabled') this.disabled = true;
  }
  getAttribute(name) {
    return this.attributes[name] ?? null;
  }
  removeAttribute(name) {
    delete this.attributes[name];
  }
  addEventListener(type, fn) {
    (this.listeners[type] ||= []).push(fn);
  }
  removeEventListener(type, fn) {
    this.listeners[type] = (this.listeners[type] || []).filter((entry) => entry !== fn);
  }
  dispatch(type, event = {}) {
    const payload = {
      type,
      target: this,
      currentTarget: this,
      preventDefault() {},
      stopPropagation() {},
      ...event,
    };
    for (const fn of this.listeners[type] || []) fn(payload);
  }
  scrollIntoView() {}
  showModal() {
    this.open = true;
  }
  close() {
    this.open = false;
  }
  focus() {}
  select() {}
  remove() {
    if (this.parentNode) {
      this.parentNode.children = this.parentNode.children.filter((child) => child !== this);
    }
  }
  querySelector(selector) {
    return this.querySelectorAll(selector)[0] || null;
  }
  querySelectorAll(selector) {
    const results = [];
    const walk = (node) => {
      for (const child of node.children) {
        if (typeof child === 'string') continue;
        if (matches(child, selector)) results.push(child);
        walk(child);
      }
    };
    walk(this);
    return results;
  }
}

function matches(node, selector) {
  if (selector.includes(',')) {
    return selector.split(',').some((entry) => matches(node, entry.trim()));
  }
  if (selector.startsWith('[')) {
    // 形如 [data-ref-from="x"][data-ref-target="y"]
    const parts = selector.match(/\[([^\]=]+)="([^"]*)"\]/g) || [];
    return parts.every((part) => {
      const [, name, value] = part.match(/\[([^\]=]+)="([^"]*)"\]/);
      return node.attributes[name] === value;
    });
  }
  if (selector.startsWith('#')) {
    const rest = selector.slice(1);
    if (rest.includes('.')) {
      const [id, ...classes] = rest.split('.');
      return node.id === id && classes.every((name) => node.classList.contains(name));
    }
    return node.id === selector.slice(1);
  }
  if (selector.startsWith('.')) {
    const classes = selector
      .slice(1)
      .split('.')
      .filter(Boolean);
    return classes.every((name) => node.classList.contains(name));
  }
  return node.tagName === selector.toUpperCase();
}

class DomDocument extends DomNode {
  constructor() {
    super('#document');
    this._byId = new Map();
    this.body = new DomNode('body');
    this.body.ownerDocument = this;
    this.body.parentNode = this;
    this.children.push(this.body);
  }
  createElement(tag) {
    const node = new DomNode(tag);
    node.ownerDocument = this;
    return node;
  }
  createTextNode(text) {
    const node = new DomNode('#text');
    node.textContent = text;
    return node;
  }
  _lazy(id) {
    if (!this._byId.has(id)) {
      const node = this.createElement('div');
      node.id = id;
      node.attributes.id = id;
      node.ownerDocument = this;
      this._byId.set(id, node);
      // 插入文档树，便于全树查询。
      this.body.append(node);
    }
    return this._byId.get(id);
  }
  getElementById(id) {
    return this._byId.get(id) || null;
  }
  querySelector(selector) {
    if (selector.startsWith('#')) return this._lazy(selector.slice(1));
    return super.querySelectorAll(selector)[0] || null;
  }
  querySelectorAll(selector) {
    if (selector.startsWith('#')) {
      // 按需把页面用到的固定元素懒创建出来，模拟浏览器已有这些节点。
      const id = selector.slice(1);
      return [this._lazy(id)];
    }
    return super.querySelectorAll(selector);
  }
}

export function createDocument() {
  return new DomDocument();
}

export {DomNode};
