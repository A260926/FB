#!/usr/bin/env node
/*!
 * 轻量 DOM/SVG 装配冒烟测试（零依赖）：
 * 用最小 Fake DOM 在 Node 中加载真实的 js/core.js + tests/cases.js + js/app.js，
 * 执行初始化、SVG 渲染、风变重算、场景切换、播放步进、存档与自检弹窗路径。
 * 它不做布局/像素渲染（那需要真实浏览器），但能验证所有 getElementById 接线、
 * 渲染函数与状态流不抛异常且产出正确内容。
 * 运行：node tests/dom-smoke.js（或 npm test）。
 */
const path = require('node:path');

let failures = 0;
function assert(cond, msg) {
  if (!cond) { failures++; console.log('  ✗ ASSERT FAIL: ' + msg); }
  else console.log('  ✓ ' + msg);
}
function approx(a, b, eps, msg) {
  assert(typeof a === 'number' && Math.abs(a - b) <= (eps || 1e-6), msg + ' (got ' + a + ', expected ≈' + b + ')');
}

/* ---------------- 最小 Fake DOM ---------------- */
class FakeClassList {
  constructor(el) { this.el = el; this.set = new Set(); }
  add(...c) { c.forEach((x) => this.set.add(x)); this.el.className = [...this.set].join(' '); }
  remove(...c) { c.forEach((x) => this.set.delete(x)); this.el.className = [...this.set].join(' '); }
  toggle(c, force) {
    const has = this.set.has(c);
    const want = force === undefined ? !has : force;
    if (want) this.add(c); else this.remove(c);
    return want;
  }
  contains(c) { return this.set.has(c); }
}
class FakeElement {
  constructor(tag, ns) {
    this.tagName = String(tag).toUpperCase();
    this.namespaceURI = ns || null;
    this.children = [];
    this.attributes = {};
    this.style = {};
    this.dataset = {};
    this._listeners = {};
    this.parentNode = null;
    this._text = '';
    this.className = '';
    this.hidden = false;
    this.value = '';
    this.checked = false;
    this.classList = new FakeClassList(this);
  }
  set textContent(v) { this._text = String(v); this.children = []; }
  get textContent() { return this._text; }
  set innerHTML(v) {
    this._html = String(v);
    this._text = String(v).replace(/<[^>]*>/g, ' ');
    this.children = [];
  }
  get innerHTML() { return this._html || ''; }
  setAttribute(k, v) { this.attributes[k] = String(v); if (k.startsWith('data-')) this.dataset[k.slice(5).replace(/-([a-z])/g, (_, c) => c.toUpperCase())] = String(v); }
  getAttribute(k) { return Object.prototype.hasOwnProperty.call(this.attributes, k) ? this.attributes[k] : null; }
  hasAttribute(k) { return Object.prototype.hasOwnProperty.call(this.attributes, k); }
  appendChild(child) { this.children.push(child); child.parentNode = this; return child; }
  get firstChild() { return this.children[0] || null; }
  removeChild(child) {
    const i = this.children.indexOf(child);
    if (i >= 0) this.children.splice(i, 1);
    child.parentNode = null;
    return child;
  }
  addEventListener(type, fn) { (this._listeners[type] = this._listeners[type] || []).push(fn); }
  removeEventListener() { /* no-op */ }
  dispatch(type, ev) { (this._listeners[type] || []).forEach((fn) => fn(ev || { target: this })); }
  click() { this.dispatch('click', { target: this }); }
  closest() { return null; }
  getBoundingClientRect() { return { left: 0, top: 0, width: 1000, height: 720, right: 1000, bottom: 720 }; }
  getScreenCTM() { return null; }
  setPointerCapture() {}
  releasePointerCapture() {}
  remove() { if (this.parentNode) this.parentNode.removeChild(this); }
  querySelectorAll() { return []; }
}

const registry = new Map();
const localStorageStore = new Map();
const fakeLocalStorage = {
  getItem: (k) => (localStorageStore.has(k) ? localStorageStore.get(k) : null),
  setItem: (k, v) => localStorageStore.set(k, String(v)),
  removeItem: (k) => localStorageStore.delete(k)
};
const documentListeners = {};
const fakeDocument = {
  readyState: 'complete',
  createElement: (tag) => new FakeElement(tag),
  createElementNS: (_ns, tag) => new FakeElement(tag, _ns),
  getElementById: (id) => {
    if (!registry.has(id)) registry.set(id, new FakeElement('div'));
    return registry.get(id);
  },
  querySelectorAll: () => [],
  addEventListener: (t, fn) => { (documentListeners[t] = documentListeners[t] || []).push(fn); },
  activeElement: null,
  body: new FakeElement('body')
};
const windowListeners = {};
const fakeWindow = {
  location: { search: '', href: 'http://localhost/' },
  addEventListener: (t, fn) => { (windowListeners[t] = windowListeners[t] || []).push(fn); },
  removeEventListener: () => {},
  DOMPoint: undefined
};

global.window = fakeWindow;
global.document = fakeDocument;
global.localStorage = fakeLocalStorage;
global.requestAnimationFrame = () => 1;
global.cancelAnimationFrame = () => {};
// Node 26 有 Blob；URL.createObjectURL 故意不提供，以验证导出失败路径被 try/catch 兜住

const Core = require('../js/core.js');
const Cases = require('./cases.js'); // UMD：CJS 下经 module.exports 返回
fakeWindow.TackCore = Core;
fakeWindow.TackCases = Cases;

console.log('— 加载 app.js（执行 init 与首帧渲染）—');
require('../js/app.js');
const Board = fakeWindow.TackBoard;
assert(!!Board && typeof Board.loadScenario === 'function', 'window.TackBoard 调试/自动化钩子已暴露');

const state = Board.state();
assert(state.plans.A.tacks.length === 1 && state.plans.B.tacks.length === 1, '默认 A/B 各有一个换舷点');
assert(registry.get('tableBody').innerHTML.includes('<tr'), '极坐标表已渲染 10 行');
assert((registry.get('tableBody').innerHTML.match(/<tr /g) || []).length === Core.DEFAULT_TABLE.length, '表行数=' + Core.DEFAULT_TABLE.length);

const cmpHtml = registry.get('comparePanel').innerHTML;
assert(cmpHtml.includes('4:59'), '对照面板显示方案 A 预计 4:59（实际 ' + Core.formatClock(Board.evals().A.totalTimeSec) + '）');
assert(cmpHtml.includes('5:26'), '对照面板显示方案 B 预计 5:26（实际 ' + Core.formatClock(Board.evals().B.totalTimeSec) + '）');
assert(cmpHtml.includes('比方案 B 快'), '对照面板给出胜负结论');
assert(cmpHtml.includes('leg-table'), '逐段明细表已渲染');

const candHtml = registry.get('candidatePanel').innerHTML;
assert((candHtml.match(/cand-card/g) || []).length >= 3, '候选面板渲染至少 3 张合法候选卡');
assert(candHtml.includes('装入方案 A') && candHtml.includes('装入方案 B'), '候选可装入 A/B');

const routeLayer = registry.get('routeLayer');
// 默认状态 4 个航段，每段 主线+命中线+箭头 = 3 节点；当前段 A 第1段额外 1 条高亮线 => 13
assert(routeLayer.children.length === 13, '路线层节点数符合预期（4段×3 + 当前段高亮1），实际 ' + routeLayer.children.length);
const markerLayer = registry.get('markerLayer');
assert(markerLayer.children.length >= 6, '标记层包含 S/T 与 A/B 换舷点手柄');
const coneLayer = registry.get('coneLayer');
assert(coneLayer.children.length >= 4, '禁航锥已绘制（扇形+两条边界+中线）');
const compassLayer = registry.get('compassLayer');
assert(compassLayer.children.length >= 10, '罗盘风标已绘制');

console.log('— 模拟风向滑块跨零调整到 350°（路线必须保留）—');
const tackABefore = JSON.stringify(state.plans.A.tacks);
const windRange = registry.get('windRange');
windRange.dispatch('input', { target: { value: '350' } });
assert(state.windFromDeg === 350, 'state.windFromDeg 更新为 350');
assert(JSON.stringify(state.plans.A.tacks) === tackABefore, '风变后学员路线坐标原样保留');
const ev350 = Board.evals();
approx(ev350.A.legs[0].relAngleDeg, 60, 1.5, '350° 风下 A 首段相对角≈60°');
approx(ev350.A.legs[1].relAngleDeg, 40, 1.5, '350° 风下 A 次段相对角≈40°（跨零边界）');
assert(registry.get('windName').textContent.includes('350'), '风向标签更新');

console.log('— 切换到岸界相切场景 —');
Board.loadScenario('tangent');
const evTan = Board.evals();
assert(evTan.B.valid === true, '相切场景方案 B 合法');
assert(evTan.B.legs[0].shore.relation === 'graze-endpoint', 'B 首段判定为擦岸端端点');
assert(evTan.B.legs[1].shore.relation === 'graze-endpoint', 'B 次段判定为擦岸端端点');
assert(registry.get('comparePanel').innerHTML.includes('擦端点'), '对照表面板标出“擦端点”徽章');
assert(registry.get('fxLayer').children.length >= 2, '特效层绘制琥珀色擦端点标记');

console.log('— 切换到目标正对风场景 —');
Board.loadScenario('deadAhead');
const evDead = Board.evals();
assert(evDead.A.valid && evDead.B.valid, '正对风场景两个装入方案均为合法换舷折线');
const direct = Core.evaluatePlan({ tacks: [] }, state.scene, Core.paramsOf ? Core.paramsOf(state) : {
  windFromDeg: state.windFromDeg, noGoHalfAngleDeg: state.noGoHalfAngleDeg, tackPenaltySeconds: state.tackPenaltySeconds, table: state.table
});
assert(direct.valid === false && direct.totalTimeSec == null, '正对风直航仍被判非法且无总时间');
const cands = Board.candidates();
assert(cands.candidates.every((c) => c.tacks.length >= 1 && c.evaluation.totalTimeSec > 0), '重算候选全部是带换舷点、时间为正的折线');

console.log('— 播放控制：下一段步进 —');
registry.get('btnPbPlay').dispatch('click', {}); // 进入播放（rAF 被桩掉，不会循环）
assert(registry.get('btnPbPlay').textContent.includes('暂停'), '播放按钮切换为暂停态');
registry.get('btnPbStep').dispatch('click', {});
const readout = registry.get('pbReadout').innerHTML;
assert(readout.includes('第 2/2 段'), '步进后读out定位到第 2 段：' + readout.slice(0, 80));
registry.get('btnPbReset').dispatch('click', {});
assert(registry.get('pbReadout').innerHTML.includes('第 1/2 段'), '复位后回到第 1 段');

console.log('— 保存两个方案与依据（localStorage + 存档面板）—');
Board.saveBoth();
assert(state.saved.length === 1 && state.saved[0].kind === 'comparison', '存档写入 1 条 A+B 对照记录');
assert(localStorageStore.has('tackboard.saved.v1'), 'localStorage 持久化存档键存在');
const archiveHtml = registry.get('archivePanel').innerHTML;
assert(archiveHtml.includes('A+B 对照') && archiveHtml.includes('导出报告 MD'), '存档面板渲染记录与导出按钮');
const savedBasis = state.saved[0].comparison;
assert(savedBasis.plans.A.legs.length === 2 && savedBasis.plans.B.legs.length === 2, '存档依据含两方案逐段计算');
assert(typeof savedBasis.verdict === 'string' && savedBasis.verdict.length > 0, '存档含对照结论');

console.log('— 自检弹窗路径（异步用例执行）—');
Board.runSelfTest();
setTimeout(() => {
  const summary = registry.get('testSummary');
  assert(summary.textContent.includes('14/14'), '页内自检在 Fake DOM 中跑完 14 组：' + summary.textContent);
  assert(summary.className.includes('pass'), '自检摘要为 pass');
  console.log('');
  if (failures === 0) {
    console.log('DOM_SMOKE_PASS：app.js 装配/渲染/交互路径全部通过');
    process.exit(0);
  } else {
    console.log('DOM_SMOKE_FAIL：' + failures + ' 项断言失败');
    process.exit(1);
  }
}, 120);
