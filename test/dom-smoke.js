#!/usr/bin/env node
/* DOM 接线冒烟测试（零依赖、手写最小 DOM 桩，不验证像素/ WebGL）：
 *  1) 静态校验 app.js 中 $('id') 引用的 id 全部存在于 index.html，且 <script>/<link> 资源存在；
 *  2) 在桩 DOM 中加载全部浏览器脚本并执行 app.js 的首次 refresh()，渲染管线不得抛错；
 *  3) 用合成事件模拟：载入三个示例、点击交换、修改元素、时间线跳转、自检运行。
 * 真正的浏览器渲染/交互由 selfcheck.html 与人工/评测浏览器完成。
 */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');

const ROOT = path.join(__dirname, '..');
const read = (p) => fs.readFileSync(path.join(ROOT, p), 'utf8');

let failures = 0;
function check(name, fn) {
  try { fn(); console.log('  PASS  ' + name); }
  catch (e) { failures++; console.log('  FAIL  ' + name + '\n        ' + String(e.message || e).split('\n').join('\n        ')); }
}

/* ---------- 1. 静态 ID / 资源核对 ---------- */
const html = read('index.html');
const htmlIds = new Set([...html.matchAll(/\sid="([^"]+)"/g)].map((m) => m[1]));
const appSrc = read('js/app.js');
const referencedIds = new Set([...appSrc.matchAll(/\$\('([A-Za-z0-9_-]+)'\)/g)].map((m) => m[1]));
// 编辑面板等区域的 id 由 app.js 模板字符串动态生成（add-el / add-order）
const dynamicIds = new Set([...appSrc.matchAll(/\sid="([A-Za-z0-9_-]+)"/g)].map((m) => m[1]));
const knownIds = new Set([...htmlIds, ...dynamicIds]);
check('app.js 引用的 ' + referencedIds.size + ' 个元素 id 均在 index.html 或动态模板中声明', () => {
  const missing = [...referencedIds].filter((id) => !knownIds.has(id));
  assert.deepEqual(missing, [], '缺失 id: ' + missing.join(', '));
});
for (const asset of ['styles.css', 'js/core.js', 'js/scenarios.js', 'js/selftest.js', 'js/svg-view.js', 'js/webgl-view.js', 'js/app.js', 'selfcheck.html']) {
  check('资源存在：' + asset, () => assert.ok(fs.existsSync(path.join(ROOT, asset))));
}
const selfcheckHtml = read('selfcheck.html');
for (const src of ['js/core.js', 'js/scenarios.js', 'js/selftest.js', 'styles.css']) {
  check('selfcheck.html 引用 ' + src, () => assert.ok(selfcheckHtml.includes(src)));
}

/* ---------- 2. 最小 DOM 桩 ---------- */
class ClassList {
  constructor() { this.set = new Set(); }
  add(...c) { c.forEach((x) => this.set.add(x)); }
  remove(...c) { c.forEach((x) => this.set.delete(x)); }
  toggle(c, force) { const on = force === undefined ? !this.set.has(c) : !!force; if (on) this.add(c); else this.remove(c); return on; }
  contains(c) { return this.set.has(c); }
}
class FakeEl {
  constructor(tag) {
    this.tagName = String(tag || 'div').toUpperCase();
    this.children = []; this.parentNode = null;
    this.attributes = {}; this.dataset = {}; this.listeners = {};
    this.style = {}; this.classList = new ClassList();
    this.textContent = ''; this.innerHTML = ''; this.value = '';
    this.checked = false; this.disabled = false; this.hidden = false;
    this.clientWidth = 900; this.clientHeight = 520;
    this.width = 0; this.height = 0; this.files = [];
  }
  get firstChild() { return this.children[0] || null; }
  setAttribute(k, v) {
    this.attributes[k] = String(v);
    if (k.startsWith('data-')) this.dataset[k.slice(5)] = String(v);
  }
  getAttribute(k) { return Object.prototype.hasOwnProperty.call(this.attributes, k) ? this.attributes[k] : null; }
  appendChild(c) { c.parentNode = this; this.children.push(c); return c; }
  removeChild(c) { const i = this.children.indexOf(c); if (i >= 0) this.children.splice(i, 1); c.parentNode = null; return c; }
  addEventListener(t, fn) { (this.listeners[t] ||= []).push(fn); }
  dispatch(t, ev) {
    const e = Object.assign({ target: this, currentTarget: this, preventDefault() {}, stopPropagation() {} }, ev || {});
    (this.listeners[t] || []).forEach((fn) => fn(e));
  }
  click() { this.dispatch('click'); }
  querySelector() { return null; }
  querySelectorAll() { return []; }
  closest() { return null; }
  getContext() { return null; } // 强制 WebGL 不可用分支（与无浏览器环境一致）
  setPointerCapture() {} releasePointerCapture() {} scrollIntoView() {}
}

const elCache = new Map();
const documentStub = {
  getElementById(id) {
    // 静态 id 与 app 模板动态 id 都返回缓存桩元素
    if (!elCache.has(id)) elCache.set(id, new FakeEl('div'));
    return elCache.get(id);
  },
  createElement: (t) => new FakeEl(t),
  createElementNS: (_ns, t) => new FakeEl(t),
  addEventListener() {},
  querySelectorAll: () => [],
  body: new FakeEl('body')
};
global.document = documentStub;
global.window = global;
global.self = global;
global.requestAnimationFrame = () => 0;
global.cancelAnimationFrame = () => {};
global.performance = { now: () => Date.now() };
global.setTimeout = () => 0;
global.clearTimeout = () => {};
global.setInterval = () => 0;
global.clearInterval = () => {};
global.localStorage = { _m: {}, getItem(k) { return Object.prototype.hasOwnProperty.call(this._m, k) ? this._m[k] : null; }, setItem(k, v) { this._m[k] = String(v); }, removeItem(k) { delete this._m[k]; } };
global.Blob = class { constructor(parts) { this.parts = parts; } };
global.URL = { createObjectURL: () => 'blob:stub', revokeObjectURL() {} };
global.FileReader = class { readAsText() {} };

global.StereoCore = require('../js/core.js');
global.StereoScenarios = require('../js/scenarios.js');
global.StereoSelfTest = require('../js/selftest.js');
require('../js/svg-view.js');
require('../js/webgl-view.js');

/* ---------- 3. 加载 app.js（执行首次 refresh） ---------- */
let bootError = null;
try { require('../js/app.js'); } catch (e) { bootError = e; }
check('app.js 在桩 DOM 中加载并完成首次渲染无异常', () => {
  assert.ok(!bootError, bootError && bootError.stack);
  const cfg = elCache.get('config-panel').innerHTML;
  assert.ok(cfg.includes('config-letter S'), '初始示例一应渲染 S 徽章，实际片段: ' + cfg.slice(0, 200));
  assert.ok(elCache.get('trace-panel').innerHTML.includes('L2'), '解释面板应含 L2 层');
  assert.ok(elCache.get('slot-cards').innerHTML.includes('slot-card'), '槽位卡片应渲染');
  assert.ok(elCache.get('editor-panel').innerHTML.includes('set-element'), '编辑面板应渲染元素调色板');
  assert.ok(elCache.get('timeline-list').innerHTML.includes('初始示例'), '时间线应含初始步骤');
});

/* ---------- 4. 合成交互 ---------- */
function delegatedClick(containerId, selectorResult) {
  const container = elCache.get(containerId);
  const handler = container.listeners.click && container.listeners.click[0];
  assert.ok(handler, containerId + ' 上应有 click 委托监听');
  handler({ target: { closest: () => selectorResult }, preventDefault() {} });
}

check('载入示例二（远端决胜）后解释出现 L2 1 vs 6', () => {
  delegatedClick('example-list', { dataset: { preset: 'remote' } });
  const trace = elCache.get('trace-panel').innerHTML;
  assert.ok(trace.includes('Z=<b>6</b>') || trace.includes('>6<'), '应出现 6 vs 1 决胜说明');
  assert.ok(elCache.get('step-info').textContent.startsWith('步骤 2'), '时间线应追加到步骤 2');
});

check('载入示例三（相同支）后构型面板显示无手性', () => {
  delegatedClick('example-list', { dataset: { preset: 'identical' } });
  const cfg = elCache.get('config-panel').innerHTML;
  assert.ok(cfg.includes('无<br>手性') || cfg.includes('无手性'), '应显示无手性');
  assert.ok(elCache.get('gl-badge').textContent === '无手性', 'GL 角标应为无手性');
});

check('回到示例一并点击交换按钮后 S → R', () => {
  delegatedClick('example-list', { dataset: { preset: 'four' } });
  // swap-a/swap-b 的 value 由 renderSlotCards 写入（默认 0 / 1）
  elCache.get('swap-a').value = '0';
  elCache.get('swap-b').value = '1';
  elCache.get('btn-swap').dispatch('click');
  const cfg = elCache.get('config-panel').innerHTML;
  assert.ok(cfg.includes('config-letter R'), '交换槽①②后应显示 R，实际: ' + cfg.slice(0, 160));
  assert.ok(elCache.get('timeline-list').innerHTML.includes('交换'), '时间线应记录交换');
});

check('编辑面板改元素（委托）不抛错且追加步骤', () => {
  const before = elCache.get('step-info').textContent;
  delegatedClick('editor-panel', { dataset: { action: 'set-element', el: 'O' } });
  const after = elCache.get('step-info').textContent;
  assert.notEqual(before, after, '修改元素应产生新步骤: ' + before + ' -> ' + after);
});

check('时间线点击第 1 步可跳回初始快照', () => {
  delegatedClick('timeline-list', { dataset: { step: '0' } });
  assert.ok(elCache.get('step-info').textContent.startsWith('步骤 1'), '应回到步骤 1');
  const cfg = elCache.get('config-panel').innerHTML;
  assert.ok(cfg.includes('config-letter S'), '初始快照应为 S');
});

check('编辑面板“添加子原子”路径不抛错且追加步骤', () => {
  documentStub.getElementById('add-el').value = 'N';
  documentStub.getElementById('add-order').value = '2';
  const panel = elCache.get('editor-panel');
  const addHandler = panel.listeners.click[1]; // 第二个委托监听处理 #btn-add-child
  assert.ok(addHandler, '应有添加子原子的 click 监听');
  addHandler({ target: { id: 'btn-add-child' }, preventDefault() {} });
  // 此前刚跳回第 1 步（游标 0），新提交会截断旧分支，时间线变为 初始 + 新操作 共 2 步
  assert.ok(elCache.get('step-info').textContent.startsWith('步骤 2 / 2'), '应在初始快照后追加添加步骤: ' + elCache.get('step-info').textContent);
});

check('自检弹窗运行共享场景全部通过（12 组）', () => {
  const report = global.StereoSelfTest.runAll(global.StereoCore, global.StereoScenarios);
  assert.equal(report.failed, 0, '自检有失败: ' + report.results.filter((r) => !r.ok).map((r) => r.name + ' ' + r.error).join('; '));
  assert.equal(report.total, 12);
});

console.log('\n----------------------------------------');
if (failures) { console.log('DOM_SMOKE_FAILED (' + failures + ')'); process.exit(1); }
console.log('DOM_SMOKE_PASSED');
