#!/usr/bin/env node
'use strict';
/*
 * 页面接线冒烟测试（零依赖迷你 DOM 垫片）。
 * 沙箱无法绑定本地端口、也没有浏览器，因此这里用最小 DOM 桩在 Node 中
 * 实际执行 js/app.js 的初始化与全部按钮/滑杆/锁定/补偿流程，
 * 捕捉 id 拼写、空引用、事件接线等运行时错误。
 * 领域算法本身由 test/model.test.js 与页面内置自检覆盖。
 * 运行：node test/dom-smoke.js
 */
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const B = require('../js/model.js');

let failures = 0;
function check(name, fn) {
  try { fn(); console.log('  SMOKE PASS  ' + name); }
  catch (e) { failures++; console.error('  SMOKE FAIL  ' + name + '\n        ' + (e.stack || e.message)); }
}

/* ---------------- 迷你 DOM ---------------- */
class El {
  constructor(tag) {
    this.tagName = (tag || 'div').toUpperCase();
    this.children = [];
    this._listeners = {};
    this._attr = {};
    this._qcache = {};
    this.dataset = {};
    this._innerHTML = '';
    this.textContent = '';
    this.value = '';
    this.checked = false;
    this.disabled = false;
    this.type = tag === 'input' ? 'text' : tag;
    this.style = {
      _props: {},
      setProperty(k, v) { this._props[k] = v; },
      getPropertyValue(k) { return this._props[k] || ''; }
    };
    this.classList = {
      _set: new Set(),
      add(c) { this._set.add(c); },
      remove(c) { this._set.delete(c); },
      toggle(c, force) { if (force === true) this._set.add(c); else if (force === false) this._set.delete(c); else this._set.has(c) ? this._set.delete(c) : this._set.add(c); },
      contains(c) { return this._set.has(c); }
    };
  }
  set innerHTML(v) { this._innerHTML = String(v); }
  get innerHTML() { return this._innerHTML; }
  setAttribute(k, v) { this._attr[k] = String(v); }
  getAttribute(k) { return this._attr[k]; }
  removeAttribute(k) { delete this._attr[k]; }
  appendChild(child) { this.children.push(child); return child; }
  addEventListener(type, fn) { (this._listeners[type] || (this._listeners[type] = [])).push(fn); }
  dispatch(type, ev) {
    const event = Object.assign({ type: type, target: this, currentTarget: this }, ev || {});
    (this._listeners[type] || []).forEach((fn) => fn.call(this, event));
  }
  querySelector(sel) {
    if (sel.startsWith('.')) {
      const cls = sel.slice(1);
      if (!this._qcache[cls]) this._qcache[cls] = new El('div');
      return this._qcache[cls];
    }
    return null;
  }
  querySelectorAll(sel) { return []; }
  scrollIntoView() { /* no-op */ }
  insertAdjacentHTML() { /* no-op */ }
}

const ids = new Map();
function el(id) {
  if (!ids.has(id)) ids.set(id, new El('div'));
  return ids.get(id);
}

const radioTargetA = new El('input'); radioTargetA.type = 'radio'; radioTargetA.value = 'before'; radioTargetA.checked = true;
const radioTargetB = new El('input'); radioTargetB.type = 'radio'; radioTargetB.value = 'manual';

const doc = {
  readyState: 'complete',
  _listeners: {},
  getElementById: (id) => el(id),
  createElement: (tag) => new El(tag),
  querySelector: (sel) => sel === '.chip-blue' ? el('chip-blue') : new El('div'),
  querySelectorAll: (sel) => sel === 'input[name="target-mode"]' ? [radioTargetA, radioTargetB] : [],
  addEventListener(type, fn) { (this._listeners[type] || (this._listeners[type] = [])).push(fn); },
  body: new El('body')
};

const sandbox = {
  console: console,
  Math: Math, JSON: JSON, Object: Object, Array: Array, String: String, Number: Number,
  Boolean: Boolean, Date: Date, RegExp: RegExp, Error: Error, Set: Set, Map: Map,
  parseInt: parseInt, parseFloat: parseFloat, isNaN: isNaN, setTimeout: setTimeout, clearTimeout: clearTimeout
};
sandbox.window = sandbox;
sandbox.document = doc;
sandbox.LightBench = B;

const appSource = fs.readFileSync(path.join(__dirname, '..', 'js', 'app.js'), 'utf8');
vm.runInNewContext(appSource, sandbox, { filename: 'js/app.js' });

const App = sandbox.LightBenchApp;

console.log('\n[DOM 冒烟] 初始化与首屏渲染');
check('app.js 在 DOM 桩中完成初始化并暴露 LightBenchApp', () => {
  assert.ok(App, 'window.LightBenchApp 未暴露');
  assert.equal(typeof App.evaluate, 'function');
});
check('首屏 = 逆光预设：合成 C=2、Δ=+1 档', () => {
  const ev = App.evaluate();
  assert.ok(Math.abs(ev.combinedLinear - 2) < 1e-12, 'C=' + ev.combinedLinear);
  assert.ok(Math.abs(ev.combinedStops - 1) < 1e-12);
  assert.ok(el('selfcheck-summary').textContent.indexOf('28/28') !== -1,
    '自检摘要: ' + el('selfcheck-summary').textContent);
});
check('五个参数行都构建了滑杆与锁定按钮引用', () => {
  const rows = el('param-rows');
  // buildParamRows 用 appendChild 加入 5 个 row 元素
  assert.equal(rows.children.length, 5);
});
check('教师控件生成了 5 个 select + 同步 select', () => {
  assert.ok(el('ambient-ref-controls').children.length >= 3);
  assert.ok(el('flash-ref-controls').children.length >= 3);
  assert.ok(el('sync-select').children.length === B.SYNC_OPTIONS.length);
});
check('预设表与故事文案已填充', () => {
  assert.ok(el('preset-body').innerHTML.indexOf('逆光人像') !== -1 || el('preset-body').innerHTML.length > 200);
  assert.ok(el('preset-story-text').textContent.length > 50);
});
check('分量卡片、等式、对照表均已渲染', () => {
  assert.ok(el('comp-cards').innerHTML.indexOf('环境光分量 A') !== -1);
  assert.ok(el('cv-eq').textContent.indexOf('C = L_A + L_F') === 0);
  assert.ok(el('compare-body').innerHTML.indexOf('环境光分量') !== -1);
  assert.ok(el('freedom-list').innerHTML.indexOf('自由量') !== -1);
  assert.ok(el('comp-preview').innerHTML.indexOf('补偿预览') !== -1);
});

console.log('\n[DOM 冒烟] 交互流程');
check('setKey 快门 +3（演示②）：环境 0.5 / 闪光 1 / C=1.5', () => {
  App.loadPreset();
  const ok = App.setKey('shutterS', 21);
  assert.equal(ok, true);
  const ev = App.evaluate();
  assert.equal(ev.dA3, -3);
  assert.equal(ev.dF3, 0);
  assert.ok(Math.abs(ev.combinedLinear - 1.5) < 1e-12);
});
check('锁定 apertureA 后 setKey 对光圈无效（返回 false）', () => {
  App.loadPreset();
  assert.equal(App.toggleLock('apertureA'), true);
  const before = App.getState().apertureA;
  assert.equal(App.setKey('apertureA', 12), false);
  assert.equal(App.getState().apertureA, before);
});
check('锁定光圈 + 用闪光功率补偿：锁定项不变、结果写入状态与提示区', () => {
  App.loadPreset();
  App.setKey('shutterS', 21);
  App.toggleLock('apertureA');
  const plan = App.compensate('flashP');
  assert.ok(plan && plan.ok, '补偿规划失败');
  const st = App.getState();
  assert.equal(st.apertureA, 15, '锁定光圈被改动');
  assert.equal(st.shutterS, 21, '快门不应被补偿改动');
  assert.equal(st.flashP, 1, '应就近调到 p=1');
  assert.ok(Math.abs(plan.residualStops) < 0.1);
  const resultHtml = el('comp-result').innerHTML;
  assert.ok(resultHtml.indexOf('自动补偿已执行') !== -1);
  assert.ok(resultHtml.indexOf('保持原值') !== -1);
});
check('点击「演示③ 锁定光圈＋补偿」按钮走通完整编排并输出演示要点', () => {
  el('demo-lock').dispatch('click');
  const st = App.getState();
  assert.equal(App.getLocks().apertureA, true);
  assert.equal(st.apertureA, 15);
  assert.equal(st.shutterS, 21);
  const html = el('comp-result').innerHTML;
  assert.ok(html.indexOf('演示要点') !== -1, '缺少演示要点说明');
  assert.ok(html.indexOf('光圈已锁定') !== -1);
});
check('点击「演示②」按钮设置快门 -1 档场景并给出 1.5 说明', () => {
  el('demo-shutter').dispatch('click');
  const ev = App.evaluate();
  assert.ok(Math.abs(ev.combinedLinear - 1.5) < 1e-12);
  assert.ok(el('comp-result').innerHTML.indexOf('fixtures/sample.json') !== -1);
});
check('点击「演示①」恢复等亮预设', () => {
  el('demo-equal').dispatch('click');
  const ev = App.evaluate();
  assert.ok(Math.abs(ev.combinedLinear - 2) < 1e-12);
  assert.equal(App.getLocks().apertureA, false);
});
check('「把当前记为前」后修改，对照表出现前后差异；恢复『前』坐标逐位回来', () => {
  App.loadPreset();
  el('btn-snapshot').dispatch('click');
  App.setKey('isoI', 3);
  assert.ok(Math.abs(App.evaluate().combinedLinear - 4) < 1e-12); // 两路各 +1 档 -> C=4
  assert.ok(el('compare-body').innerHTML.indexOf('cell-after') !== -1);
  el('btn-restore-before').dispatch('click');
  const st = App.getState();
  assert.deepEqual(st, B.BACKLIT_PORTRAIT.state);
  assert.ok(Math.abs(App.evaluate().combinedLinear - 2) < 1e-12);
});
check('手动目标滑杆与目标值渲染不报错', () => {
  const range = el('target-range');
  range.value = '6';
  range.dispatch('input');
  assert.equal(sandbox.document.querySelectorAll('input[name="target-mode"]')[1].checked, true);
  assert.ok(el('target-value').textContent.indexOf('C*=') !== -1);
  // 切回『前』目标
  radioTargetA.checked = true;
  radioTargetA.dispatch('change');
  assert.ok(el('comp-preview').innerHTML.indexOf('补偿预览') !== -1);
});
check('重新运行自检按钮渲染 28 项', () => {
  el('btn-selfcheck').dispatch('click');
  assert.ok(el('selfcheck-summary').textContent.indexOf('28/28') !== -1);
  assert.ok(el('selfcheck-list').innerHTML.indexOf('逆光预设') !== -1);
});

console.log('\n========================================');
console.log('DOM 冒烟结果：' + (failures === 0 ? 'ALL_SMOKE_PASS' : failures + ' 项失败'));
process.exit(failures === 0 ? 0 : 1);
