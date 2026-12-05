// 轻量 DOM/SVG 桩：仅实现本应用用到的 API，用于在 Node 中做控制器集成测试。
class StubElement {
  constructor(tag = 'div') {
    this.tag = tag;
    this.children = [];
    this.attrs = {};
    this.style = {};
    this.dataset = {};
    this.classList = {
      _set: new Set(),
      add: (...c) => c.forEach((x) => this.classList._set.add(x)),
      remove: (...c) => c.forEach((x) => this.classList._set.delete(x)),
      toggle: (c, force) => {
        const on = force === undefined ? !this.classList._set.has(c) : force;
        on ? this.classList._set.add(c) : this.classList._set.delete(c);
      },
      contains: (c) => this.classList._set.has(c),
    };
    this._listeners = new Map();
    this.textContent = '';
    this.innerHTML = '';
    this.value = '';
    this.disabled = false;
    this.title = '';
  }
  setAttribute(k, v) { this.attrs[k] = String(v); }
  getAttribute(k) { return this.attrs[k]; }
  appendChild(c) { this.children.push(c); return c; }
  append(...nodes) { for (const n of nodes) this.appendChild(n); }
  removeChild(c) { const i = this.children.indexOf(c); if (i >= 0) this.children.splice(i, 1); }
  get firstChild() { return this.children[0] || null; }
  addEventListener(type, fn) {
    if (!this._listeners.has(type)) this._listeners.set(type, []);
    this._listeners.get(type).push(fn);
  }
  dispatch(type, event) {
    for (const fn of this._listeners.get(type) || []) fn(event);
  }
  setPointerCapture() {}
  getBoundingClientRect() { return { left: 0, top: 0, right: 900, bottom: 620, width: 900, height: 620 }; }
  closest() { return this._closestSelf || null; }
}

export function makeDom() {
  const ids = [
    'stage', 'btn-undo', 'btn-reselect', 'btn-clear', 'rail-angle', 'rail-angle-val',
    'replay-slider', 'replay-prev', 'replay-next', 'banner-close', 'replay', 'replay-info',
    'dof-number', 'dof-vars', 'dof-rows', 'dof-rank', 'dof-redundant', 'dof-note',
    'constraint-list', 'banner', 'banner-text', 'meta-title', 'meta-desc',
  ];
  const byId = new Map();
  for (const id of ids) byId.set(id, new StubElement('div'));
  const tools = ['select', 'add-bar', 'add-fixed', 'add-rotary', 'add-rail']
    .map((t) => { const e = new StubElement('button'); e.dataset.tool = t; return e; });
  const fixtures = ['four-bar', 'slider-crank', 'inconsistent']
    .map((f) => { const e = new StubElement('button'); e.dataset.fixture = f; return e; });

  const documentStub = {
    createElementNS: (_ns, tag) => new StubElement(tag),
    createElement: (tag) => new StubElement(tag),
    querySelector: (sel) => byId.get(sel.replace('#', '')) || null,
    querySelectorAll: (sel) => {
      if (sel === 'button.tool') return tools;
      if (sel === 'button.fixture') return fixtures;
      return [];
    },
  };
  const windowStub = {
    _listeners: new Map(),
    addEventListener(type, fn) {
      if (!this._listeners.has(type)) this._listeners.set(type, []);
      this._listeners.get(type).push(fn);
    },
    dispatch(type, event) { for (const fn of this._listeners.get(type) || []) fn(event); },
  };
  return { document: documentStub, window: windowStub, byId, tools, fixtures, StubElement };
}

// 构造一个指向某铰的指针事件目标
export function jointTarget(stub, jointId) {
  const el = new stub.StubElement('circle');
  el.dataset.joint = jointId;
  el._closestSelf = el;
  return el;
}
