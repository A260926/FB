// 界面冒烟测试：用最小 DOM 替身加载 src/app.js，走通 解析→单步→换策略连续规约→
// 跳回历史分叉→存档 的主流程，确保渲染逻辑无运行时错误。
// 运行：node --test tests/
import test from 'node:test';
import assert from 'node:assert/strict';

// ---- 最小 DOM 替身 ----
class El {
  constructor(tag) {
    this.tagName = tag;
    this.children = [];
    this.attributes = {};
    this.dataset = {};
    this.style = {};
    this.value = '';
    this._text = '';
    this._listeners = {};
    const classes = new Set();
    this.classList = {
      add: (...c) => c.forEach((x) => classes.add(x)),
      toggle: (c, force) => { (force ?? !classes.has(c)) ? classes.add(c) : classes.delete(c); },
      contains: (c) => classes.has(c),
    };
    Object.defineProperty(this, 'className', {
      set: (v) => { classes.clear(); v.split(/\s+/).filter(Boolean).forEach((c) => classes.add(c)); },
      get: () => [...classes].join(' '),
    });
  }
  set textContent(v) { this._text = String(v); this.children = []; }
  get textContent() { return this._text + this.children.map((c) => c.textContent).join(''); }
  set innerHTML(v) { this._text = String(v); this.children = []; }
  get innerHTML() { return this._text; }
  setAttribute(k, v) { this.attributes[k] = String(v); }
  appendChild(c) { this.children.push(c); return c; }
  append(...cs) { cs.forEach((c) => this.children.push(c)); }
  addEventListener(type, fn) { (this._listeners[type] ??= []).push(fn); }
  fire(type, ev = {}) { (this._listeners[type] || []).forEach((f) => f(ev)); }
  *walk() { yield this; for (const c of this.children) yield* c.walk(); }
  querySelector(sel) { return [...this.walk()].find((el) => matches(el, sel)) || null; }
  querySelectorAll(sel) { return [...this.walk()].filter((el) => matches(el, sel)); }
}

function matchSimple(el, simple) {
  const m = /^(?:(\w+))?(?:#([\w-]+))?(?:\[([\w-]+)(?:="([^"]*)")?\])?$/.exec(simple);
  if (!m) return false;
  const [, tag, id, attr, val] = m;
  if (tag && el.tagName !== tag) return false;
  if (id && el.attributes.id !== id && el._id !== id) return false;
  if (attr && !(attr in el.dataset ? (val === undefined || el.dataset[attr] === val) : false)) {
    // dataset 键为 camelCase；此处测试只用 data-id / data-ex
    const key = attr.replace(/^data-/, '').replace(/-(\w)/g, (_, c) => c.toUpperCase());
    if (!(key in el.dataset)) return false;
    if (val !== undefined && el.dataset[key] !== val) return false;
  }
  return true;
}

function matches(el, selector) {
  // 只支持测试用到的形式："tag"、"[attr]"、"#id tag[data-id=...]"、"g[data-id=...]"
  const parts = selector.trim().split(/\s+/);
  return matchSimple(el, parts[parts.length - 1]);
}

const byId = new Map();
const documentStub = {
  getElementById(id) {
    if (!byId.has(id)) {
      const el = new El('div');
      el._id = id;
      el.attributes.id = id;
      byId.set(id, el);
    }
    return byId.get(id);
  },
  createElement: (tag) => new El(tag),
  createElementNS: (ns, tag) => new El(tag),
  querySelectorAll(sel) {
    if (sel === '[data-ex]') {
      return ['capture', 'shadow', 'omega', 'eta_like'].map((k) => {
        const b = new El('button');
        b.dataset.ex = k;
        return b;
      });
    }
    return [];
  },
};

const store = new Map();
globalThis.localStorage = {
  getItem: (k) => (store.has(k) ? store.get(k) : null),
  setItem: (k, v) => store.set(k, String(v)),
  removeItem: (k) => store.delete(k),
};
globalThis.document = documentStub;

const countButtons = (el) => [...el.walk()].filter((c) => c.tagName === 'button').length;

test('界面主流程：渲染、单步、换策略连续规约、历史分叉、存档恢复', async () => {
  documentStub.getElementById('strategy').value = 'normal';
  documentStub.getElementById('limit').value = '20';
  await import('../src/app.js'); // 加载即完成首次渲染

  const history = documentStub.getElementById('history');
  const textview = documentStub.getElementById('textview');
  const fvview = document.getElementById('fvview');
  assert.ok(textview.children.length > 0, '文本视图已渲染分词');
  assert.ok(fvview.innerHTML.includes('y'), '自由变量集合显示 y');
  assert.equal(countButtons(history), 1, '初始只有输入状态');

  // 单步规约（正规序）：(λx.λy.x) y → λy₁. y
  documentStub.getElementById('step-btn').fire('click');
  assert.equal(countButtons(history), 2, '单步后历史增长');
  assert.ok(documentStub.getElementById('status-line').textContent.includes('正规形'), '一步即达正规形');

  // 换成发散项，连续规约应暂停而不是声称正规形
  documentStub.getElementById('expr').value = '(lambda x. x x) (lambda x. x x)';
  documentStub.getElementById('parse-btn').fire('click');
  documentStub.getElementById('run-btn').fire('click');
  const status = documentStub.getElementById('status-line');
  assert.ok(status.textContent.includes('暂停'), 'Ω 连续规约按步数暂停');
  assert.ok(!status.textContent.includes('✓'), '不能声称找到正规形');
  assert.equal(countButtons(history), 21, '输入 + 20 步');

  // 跳回中间状态再分叉：点击历史中第 2 个条目（第 1 步），改应用序再单步
  const entries = [...history.walk()].filter((c) => c.tagName === 'button');
  entries[1].fire('click');
  documentStub.getElementById('strategy').value = 'applicative';
  documentStub.getElementById('step-btn').fire('click');
  assert.equal(countButtons(history), 22, '旧路径保留，分叉新增一条');

  // 存档包含全部分支与当前选择
  const saved = JSON.parse(store.get('lambda-workbench-v1'));
  assert.equal(saved.doc.states.length, 22);
  assert.ok(saved.doc.current);
  assert.ok(saved.counters.node > 1);
});
