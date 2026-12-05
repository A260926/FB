// App 引导与交互冒烟测试：用自包含的迷你 DOM 垫片在 Node 中加载真实 src/app.js，
// 验证启动渲染、示例切换、候选卡生成与锁定交互链路不抛运行时错误。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const repoRoot = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

// ---------------- 迷你 DOM ----------------
class ClassList {
  constructor(el) {
    this.el = el;
  }
  _classes() {
    return (this.el.attrs.class || '').split(/\s+/).filter(Boolean);
  }
  add(...cs) {
    const cur = new Set(this._classes());
    cs.forEach((c) => cur.add(c));
    this.el.attrs.class = [...cur].join(' ');
  }
  remove(...cs) {
    const cur = this._classes().filter((c) => !cs.includes(c));
    this.el.attrs.class = cur.join(' ');
  }
  toggle(c, force) {
    const has = this._classes().includes(c);
    const want = force === undefined ? !has : force;
    if (want && !has) this.add(c);
    if (!want && has) this.remove(c);
    return want;
  }
  contains(c) {
    return this._classes().includes(c);
  }
}

class El {
  constructor(tag, doc) {
    this.tagName = tag.toUpperCase();
    this.doc = doc;
    this.attrs = {};
    this.children = [];
    this.parentNode = null;
    this.listeners = {};
    this.classList = new ClassList(this);
    this.dataset = {};
    this.value = '';
    this.hidden = false;
    this._html = '';
    this.textContent = '';
  }
  setAttribute(k, v) {
    this.attrs[k] = String(v);
    if (k === 'id') this._id = String(v);
    if (k === 'class') this.attrs.class = String(v);
    if (k.startsWith('data-')) {
      const camel = k.slice(5).replace(/-([a-z])/g, (_, c) => c.toUpperCase());
      this.dataset[camel] = String(v);
    }
  }
  get id() {
    return this.attrs.id ?? '';
  }
  set id(v) {
    this.setAttribute('id', v);
  }
  getAttribute(k) {
    return this.attrs[k] ?? null;
  }
  appendChild(child) {
    if (typeof child === 'string') child = this.doc.createTextNode(child);
    child.parentNode = this;
    this.children.push(child);
    return child;
  }
  append(...kids) {
    for (const k of kids) this.appendChild(k);
  }
  removeChild(child) {
    const i = this.children.indexOf(child);
    if (i >= 0) this.children.splice(i, 1);
    child.parentNode = null;
    return child;
  }
  get firstChild() {
    return this.children[0] ?? null;
  }
  set innerHTML(v) {
    this._html = String(v);
    this.children = [];
  }
  get innerHTML() {
    return this._html;
  }
  addEventListener(type, fn) {
    (this.listeners[type] ??= []).push(fn);
  }
  dispatch(type, event = {}) {
    const ev = { target: this, stopPropagation() { this._stopped = true; }, ...event };
    let node = this;
    while (node) {
      for (const fn of node.listeners[type] || []) fn(ev);
      if (ev._stopped) break;
      node = node.parentNode;
    }
    return ev;
  }
  click() {
    return this.dispatch('click');
  }
  scrollIntoView() {
    /* 垫片：浏览器中用于滚动到对照卡 */
  }
  querySelector(sel) {
    return queryAll(this, sel)[0] ?? null;
  }
  querySelectorAll(sel) {
    return queryAll(this, sel);
  }
  closest(sel) {
    let n = this;
    while (n && n instanceof El) {
      if (simpleMatch(n, sel)) return n;
      n = n.parentNode;
    }
    return null;
  }
}

class TextNode {
  constructor(text) {
    this.text = String(text);
    this.children = [];
    this.parentNode = null;
  }
}

function simpleMatch(el, tok) {
  // 支持 tag.class#id[attr=val] 的组合（本测试用到的子集）
  let t = tok;
  let tag = null;
  const tagM = /^[a-zA-Z][a-zA-Z0-9-]*/.exec(t);
  if (tagM && !t.startsWith('.') && !t.startsWith('#') && !t.startsWith('[')) {
    tag = tagM[0].toLowerCase();
    t = t.slice(tag.length);
  }
  if (tag && el.tagName.toLowerCase() !== tag) return false;
  const idM = /#([\w-]+)/.exec(t);
  if (idM && el._id !== idM[1]) return false;
  const classMs = t.match(/\.([\w-]+)/g) || [];
  for (const cm of classMs) {
    if (!el.classList.contains(cm.slice(1))) return false;
  }
  const attrMs = t.match(/\[([\w-]+)(?:=([^\]]+))?\]/g) || [];
  for (const am of attrMs) {
    const m = /\[([\w-]+)(?:=(?:"?)([^\]"]+)(?:"?)?)?\]/.exec(am);
    if (!(m[1] in el.attrs)) return false;
    if (m[2] !== undefined && el.attrs[m[1]] !== m[2]) return false;
  }
  return true;
}

function queryAll(root, selector) {
  const tokens = selector.trim().split(/\s+/);
  const all = [];
  const collect = (n) => {
    for (const c of n.children || []) {
      if (c instanceof El) {
        all.push(c);
        collect(c);
      }
    }
  };
  collect(root);
  if (tokens.length === 1) return all.filter((el) => simpleMatch(el, tokens[0]));
  // 仅需支持单个后代组合器：祖先 token + 后代 token
  const [anc, desc] = tokens;
  return all.filter((el) => simpleMatch(el, desc) && el.closest(anc));
}

function makeDocument() {
  const doc = {
    createElementNS: (_ns, tag) => {
      const el = new El(tag, doc);
      el.namespaceURI = _ns;
      return el;
    },
    createElement: (tag) => {
      const el = new El(tag, doc);
      el.namespaceURI = 'http://www.w3.org/1999/xhtml';
      return el;
    },
    createTextNode: (text) => new TextNode(text),
    querySelector(sel) {
      return body.querySelector(sel);
    },
    querySelectorAll(sel) {
      return body.querySelectorAll(sel);
    },
  };
  const body = new El('body', doc);
  body.namespaceURI = 'http://www.w3.org/1999/xhtml';
  doc.body = body;
  return doc;
}

function textOf(node) {
  if (node instanceof TextNode) return node.text;
  let out = node._html || '';
  for (const c of node.children || []) out += textOf(c);
  if ((!node.children || node.children.length === 0) && !node._html && node.textContent) out += node.textContent;
  return out;
}

// ---------------- 引导真实 app.js ----------------
const doc = makeDocument();
globalThis.document = doc;
const store = new Map();
globalThis.localStorage = {
  getItem: (k) => (store.has(k) ? store.get(k) : null),
  setItem: (k, v) => store.set(k, String(v)),
  removeItem: (k) => store.delete(k),
};
globalThis.window = globalThis;

const SHELL_IDS = [
  'editor-wrap', 'parse-error', 'example-buttons', 'matrix-svg', 'pure-summary',
  'overview', 'br-graph-wrap', 'compare-card', 'candidates', 'lock-panel',
  'log-list', 'log-count', 'dim-m', 'dim-n', 'btn-export', 'btn-print',
  'btn-clear-log', 'btn-log-export', 'btn-restore-example',
];
for (const id of SHELL_IDS) {
  const el = doc.createElement('div');
  el.setAttribute('id', id);
  if (id === 'dim-m' || id === 'dim-n') el.tagName = 'SELECT';
  doc.body.appendChild(el);
}

await import(path.join(repoRoot, 'src', 'app.js'));

test('app 启动：默认猜硬币示例渲染出 9 张候选卡、矩阵 SVG 与锁定结果', () => {
  const cards = doc.querySelectorAll('#candidates .cand');
  assert.equal(cards.length, 9);
  assert.ok(doc.querySelector('#matrix-svg').children.some((c) => c.tagName.toLowerCase() === 'svg'));
  const lockResult = doc.querySelector('#lock-result');
  assert.ok(lockResult, '锁定结果区应存在');
  const lockText = textOf(lockResult);
  assert.ok(lockText.includes('锁定成功'), lockText.slice(0, 300));
  assert.ok(lockText.includes('1/2'));
  // 总览统计
  assert.ok(textOf(doc.querySelector('#overview')).includes('49') === false); // 2×2 只有 9 个支持对
  assert.ok(textOf(doc.querySelector('#overview')).includes('9'));
  // 示例按钮 3 个且默认高亮 pennies
  const exBtns = doc.querySelectorAll('.example-btn');
  assert.equal(exBtns.length, 3);
  assert.ok(exBtns[0].classList.contains('active'));
  // 编辑器 2×2 = 4 个格子、8 个输入
  const inputs = doc.querySelectorAll('#editor-wrap input');
  assert.equal(inputs.length, 8);
  // 表单控件必须是 HTML 命名空间（h() 不能把 input/button 建成 SVG 元素）
  assert.ok(inputs[0].namespaceURI === 'http://www.w3.org/1999/xhtml');
  const lockCand = doc.querySelector('#lock-cand');
  assert.ok(lockCand.namespaceURI === 'http://www.w3.org/1999/xhtml');
  // 矩阵图根节点必须是 SVG 命名空间
  const matrixSvg = doc.querySelector('#matrix-svg').children[0];
  assert.equal(matrixSvg.namespaceURI, 'http://www.w3.org/2000/svg');
});

test('点击示例「退化线段」：候选含 5 个保留且锁定面板默认切到线段切片', () => {
  const degBtn = doc.querySelectorAll('.example-btn')[2];
  degBtn.click();
  const cards = doc.querySelectorAll('#candidates .cand');
  const retained = cards.filter((c) => c.classList.contains('retain'));
  assert.equal(retained.length, 5);
  const lockText = textOf(doc.querySelector('#lock-result'));
  assert.ok(lockText.includes('锁定成功'));
  // 默认锁定 q1=1/2 切片（中点），剩余集合为点
  assert.ok(lockText.includes('一个点') || lockText.includes('线段'));
  // 日志记录了示例载入
  assert.ok(textOf(doc.querySelector('#log-list')).includes('载入示例'));
});

test('锁定偏离均衡值：性别战 q1 锁 1/2 报告精确冲突与失效约束', () => {
  doc.querySelectorAll('.example-btn')[1].click(); // 性别战
  const valueInput = doc.querySelector('#lock-value-text');
  assert.ok(valueInput, '锁定值输入应存在');
  valueInput.value = '1/2';
  valueInput.dispatch('input');
  const lockText = textOf(doc.querySelector('#lock-result'));
  assert.ok(lockText.includes('锁定冲突'), lockText.slice(0, 400));
  assert.ok(lockText.includes('1/4')); // 方程组要求值
  assert.ok(lockText.includes('失效约束'));
});

test('维度切到 3×3：枚举 49 个支持对并渲染单纯形图；卡片可展开', () => {
  const dimM = doc.querySelector('#dim-m');
  const dimN = doc.querySelector('#dim-n');
  dimM.value = '3';
  dimN.value = '3';
  dimM.dispatch('change');
  dimN.dispatch('change');
  // 两次 change 都会触发 onDim：第一次 2→3（n 仍 2），第二次 3→3 且 n 2→3
  const cards = doc.querySelectorAll('#candidates .cand');
  assert.equal(cards.length, 49);
  assert.ok(doc.querySelectorAll('.ternary-svg').length > 0, '3 策略因子应渲染单纯形 SVG');
  assert.equal(doc.querySelectorAll('#editor-wrap input').length, 18); // 9 格 × 2 输入

  // 展开一张默认折叠的（被剔除）候选卡
  const allCards = doc.querySelectorAll('#candidates .cand');
  const collapsed = allCards.find((c) => !c.classList.contains('open'));
  assert.ok(collapsed, '3×3 下应有默认折叠的剔除卡');
  const head = collapsed.querySelector('.cand-head');
  head.click();
  assert.ok(collapsed.classList.contains('open'));
  const body = collapsed.querySelector('.cand-body');
  assert.equal(body.hidden, false);
  // 再点一次应折叠回去
  head.click();
  assert.ok(!collapsed.classList.contains('open'));
  assert.equal(body.hidden, true);
});

test('日志「对照当前」按钮可生成旧解对照卡', () => {
  // 先制造一条历史：切回猜硬币（产生日志条目）
  doc.querySelectorAll('.example-btn')[0].click();
  const compareBtns = doc.querySelectorAll('[data-compare]');
  assert.ok(compareBtns.length >= 1);
  compareBtns[0].click();
  const compareCard = doc.querySelector('#compare-card');
  assert.equal(compareCard.hidden, false);
  assert.ok(textOf(compareCard).includes('旧解对照') || textOf(compareCard).includes('对照'));
});
