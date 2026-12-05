// 最小 DOM 垫片下的应用初始化冒烟测试：不依赖浏览器或 npm 包，
// 验证 app.mjs 的 init()、参数变更重算、渲染与判决表构建路径不抛异常。
import { test } from 'node:test';
import assert from 'node:assert/strict';

class FakeElement {
  constructor(canvas = false) {
    this.isCanvas = canvas;
    this.innerHTML = '';
    this.textContent = '';
    this.value = '';
    this.style = {};
    this.dataset = {};
    this.files = [];
    this.classList = { toggle() {}, add() {}, remove() {} };
    this._listeners = new Map();
  }
  addEventListener(type, fn) {
    if (!this._listeners.has(type)) this._listeners.set(type, []);
    this._listeners.get(type).push(fn);
  }
  dispatch(type, evt = {}) {
    for (const fn of this._listeners.get(type) ?? []) fn(evt);
    const onFn = this['on' + type]; // 支持 app 中的 el.onclick = ... 赋值
    if (onFn) onFn(evt);
  }
  getContext() {
    return new Proxy({}, { get: (t, p) => (p in t ? t[p] : () => {}), set: (t, p, v) => { t[p] = v; return true; } });
  }
  getBoundingClientRect() { return { width: 820, left: 0, top: 0 }; }
  querySelectorAll() { return []; }
  scrollIntoView() {}
  click() {}
}

const elements = new Map();
const canvasIds = new Set(['waveCv', 'eyeCv', 'mseCv', 'coefCv']);
globalThis.document = {
  querySelector(sel) {
    if (!elements.has(sel)) elements.set(sel, new FakeElement(canvasIds.has(sel.slice(1))));
    return elements.get(sel);
  },
  querySelectorAll() { return []; },
  createElement() { return new FakeElement(); }
};
const store = new Map();
globalThis.localStorage = {
  getItem: (k) => (store.has(k) ? store.get(k) : null),
  setItem: (k, v) => store.set(k, String(v)),
  removeItem: (k) => store.delete(k)
};
globalThis.window = { devicePixelRatio: 1, addEventListener() {} };
globalThis.URL.createObjectURL = () => 'blob:fake';
globalThis.URL.revokeObjectURL = () => {};

const { runSimulation } = await import('../src/sim.mjs');

test('app.mjs 初始化：控件构建、首次仿真与全部渲染路径无异常', async () => {
  await import('../js/app.mjs');
  const stats = elements.get('#stats');
  assert.ok(stats.innerHTML.includes('正式判决符号'));
  assert.ok(stats.innerHTML.includes('BER'));
  const table = elements.get('#decisionTable');
  assert.ok(table.innerHTML.includes('真实'));
  assert.ok(table.innerHTML.includes('误码') || table.innerHTML.includes('正确'));
});

test('改变相位触发整条流水线重算（采样索引随之改变，而非仅移动竖线）', () => {
  const before = elements.get('#stats').innerHTML;
  const phaseSlider = elements.get('#phase');
  phaseSlider.value = '1';
  phaseSlider.dispatch('input');
  const after = elements.get('#stats').innerHTML;
  // 统计面板被重新渲染；用核心模块旁证相位 1 的采样网格确实不同
  const r = runSimulation({ phase: 1 });
  assert.equal(r.sampleIndices[0], r.pulseHalf + 1 - 4);
  assert.ok(after.includes('BER'));
  assert.notEqual(before, after);
});

test('多径滑块与种子变更路径无异常，参数可写入 localStorage', () => {
  elements.get('#tap1').dispatch('input', { target: { value: '0.8' } });
  const seed = elements.get('#seed');
  seed.value = '42';
  seed.dispatch('change');
  elements.get('#saveBtn').dispatch('click');
  assert.ok(store.has('eye-bench-params-v1'));
  const saved = JSON.parse(store.get('eye-bench-params-v1'));
  assert.equal(saved.seed, 42);
  assert.ok(Math.abs(saved.taps[1].gain - 0.8) < 1e-9);
});

test('步进按钮移动游标并刷新状态面板', () => {
  const status = elements.get('#status');
  elements.get('#stepFwd').dispatch('click');
  assert.ok(status.textContent.includes('游标样本 n=1'));
  elements.get('#stepBack').dispatch('click');
  assert.ok(status.textContent.includes('游标样本 n=0'));
  elements.get('#snapBtn').dispatch('click');
  assert.ok(elements.get('#snapshotInfo').innerHTML.includes('快照参数'));
});
