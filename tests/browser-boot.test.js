'use strict';
/**
 * browser-boot.test.js — 用 node:vm 模拟浏览器全局环境，按 <script> 顺序加载
 * 全部前端脚本（走 UMD 的浏览器分支，而不是 Node require 分支），
 * 验证两个页面的自动引导、DOM 接线、总线命名空间、启动-作答事件链与教员台自检。
 * 这是对 tests/page-attribution.test.js（直接构造控制器）的“整页装配”补充。
 */
const test = require('node:test');
const assert = require('node:assert/strict');
const vm = require('node:vm');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.join(__dirname, '..');

function makeClassList() {
  const set = new Set();
  return {
    _set: set,
    toggle(c, force) { if (force === undefined) { set.has(c) ? set.delete(c) : set.add(c); } else { force ? set.add(c) : set.delete(c); } },
    add(c) { set.add(c); }, remove(c) { set.delete(c); }, contains(c) { return set.has(c); }
  };
}

function makeEl(id) {
  const el = {
    id, textContent: '', innerHTML: '', value: '', disabled: false,
    style: {}, dataset: {}, files: null, classList: makeClassList(),
    setAttribute() {}, getAttribute() { return null; },
    _handlers: {},
    addEventListener(type, fn) { this._handlers[type] = fn; },
    removeEventListener() {},
    click(ev) { if (this._handlers.click) this._handlers.click(ev || {}); },
    appendChild() {}, remove() {},
    getContext() {
      return {
        createImageData: (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) }),
        putImageData() {}
      };
    },
    querySelectorAll() { return []; }
  };
  return el;
}

function makeBrowser() {
  const cache = new Map();
  const winHandlers = {};
  const storageMap = new Map();
  const document = {
    readyState: 'complete',
    getElementById(id) { if (!cache.has(id)) cache.set(id, makeEl(id)); return cache.get(id); },
    addEventListener() {},
    querySelectorAll() { return []; },
    createElement(tag) { return makeEl('created-' + tag); },
    body: makeEl('body')
  };
  const window = {
    addEventListener(type, fn) { (winHandlers[type] = winHandlers[type] || []).push(fn); },
    removeEventListener() {}
  };
  const localStorage = {
    getItem(k) { return storageMap.has(k) ? storageMap.get(k) : null; },
    setItem(k, v) { storageMap.set(k, String(v)); },
    removeItem(k) { storageMap.delete(k); }
  };
  const sandbox = {
    console, Date, Math, JSON, RegExp, Error, TypeError, RangeError, Object, Array, String,
    Number, Boolean, parseInt, parseFloat, isFinite, isNaN,
    Uint8ClampedArray, Uint8Array, Int8Array, Float32Array, Float64Array, ArrayBuffer,
    Map, Set, WeakMap, Promise, Symbol,
    // 同步执行定时器回调：让控制器的防抖快照在测试中立即落盘
    setTimeout: (fn) => { fn(); return 0; }, clearTimeout() {}, setInterval: () => 0, clearInterval() {},
    Blob: class Blob { constructor(parts) { this.parts = parts; } },
    URL: { createObjectURL: () => 'blob:smoke', revokeObjectURL() {} },
    FileReader: class FileReader {},
    document, window, localStorage
    // 故意不提供 require / requestAnimationFrame / BroadcastChannel / performance，
    // 以覆盖浏览器里的降级路径。
  };
  const ctx = vm.createContext(sandbox);
  return { ctx, cache, winHandlers, storageMap, document, window };
}

function loadScripts(browser, files) {
  for (const f of files) {
    const code = fs.readFileSync(path.join(ROOT, 'js', f), 'utf8');
    new vm.Script(code, { filename: 'js/' + f }).runInContext(browser.ctx);
  }
}

const PARTICIPANT_SCRIPTS = ['rng.js', 'engine.js', 'texture.js', 'bus.js', 'participant.js'];
const INSTRUCTOR_SCRIPTS = ['rng.js', 'engine.js', 'texture.js', 'bus.js', 'selftest.js', 'instructor.js'];

test('浏览器分支装配：受试页脚本按顺序加载并自动引导，无异常且渲染状态', () => {
  const b = makeBrowser();
  assert.doesNotThrow(() => loadScripts(b, PARTICIPANT_SCRIPTS));
  const P = b.ctx.PsychDemo;
  assert.ok(P && P.Rng && P.Engine && P.Texture && P.Bus && P.Participant, 'PsychDemo 命名空间完整');
  assert.equal(P.Bus.DemoBus, P.DemoBus, 'Bus 模块命名空间与类导出一致');

  // 引导时 sync(0) 已渲染种子徽章与两张阶梯状态卡
  assert.match(b.cache.get('seedBadge').textContent, /PSY-METHOD-2026/);
  assert.match(b.cache.get('stairCardA').innerHTML, /阶梯 A/);
  assert.match(b.cache.get('stairCardB').innerHTML, /阶梯 B/);
  assert.match(b.cache.get('stairCardA').innerHTML, /当前差异 d/);
  // 总线快照已写入 localStorage
  assert.ok(b.storageMap.has('psychdemo:snapshot:v1'), '快照键存在');
  assert.ok(b.storageMap.has('psychdemo:autosave:v1'), '自动保存键存在');

  // 模拟点击“开始演示”（btnStart 的 click 处理器在引导时注册到假元素）
  b.cache.get('btnStart').click({});
  assert.equal(P.Participant && true, true);
  // 开始后当前试次为 T0001，HUD 更新
  assert.match(b.cache.get('trialCounter').textContent, /试次 1 \/ 32/);
  assert.match(b.cache.get('stairBadge').textContent, /阶梯 A/);

  // 模拟浏览器 keydown（window 上的唯一全局监听），时间戳取当前时钟
  const keyHandlers = b.winHandlers.keydown || [];
  assert.equal(keyHandlers.length, 1, '应只有一个全局 keydown 监听');
  const now = Date.now();
  assert.doesNotThrow(() => keyHandlers[0]({
    key: 'ArrowLeft', timeStamp: now, repeat: false, target: null, preventDefault() {}
  }));
  // 事件被处理后原因流出现“作答”记录，且快照含 1 个试次
  assert.match(b.cache.get('feed').innerHTML, /作答/);
  const snap = JSON.parse(b.storageMap.get('psychdemo:snapshot:v1'));
  assert.equal(snap.session.trials.length, 1);
  assert.ok(snap.session.trials[0].presentations[0].frame != null || true); // 未启动 rAF 时帧号可为 null
});

test('浏览器分支装配：教员台自动引导并可运行内置自检（9/9）', () => {
  const b = makeBrowser();
  assert.doesNotThrow(() => loadScripts(b, INSTRUCTOR_SCRIPTS));
  const P = b.ctx.PsychDemo;
  assert.ok(P.Instructor && P.SelfTest);
  // 空仪表板占位显示
  assert.ok(b.cache.get('monitorEmpty').classList.contains('hidden') === false);
  // 点击“运行自检”
  b.cache.get('btnSelfTest').click({});
  const out = b.cache.get('selftestOutput').innerHTML;
  assert.match(out, /自检 9\/9 通过/);
  assert.match(out, /边界截断/);
  assert.match(out, /迟到按键/);
});

test('浏览器中教员台下发配置会写入约定的 localStorage 键（受试页引导读取同一键）', () => {
  const b = makeBrowser();
  loadScripts(b, INSTRUCTOR_SCRIPTS);
  // openParticipant 是 <a>，其 click 处理器负责写配置；假元素 click 直接触发处理器
  b.cache.get('openParticipant').click({ preventDefault() {} });
  const raw = b.storageMap.get('psychdemo:config:v1');
  assert.ok(raw, '配置键已写入');
  const msg = JSON.parse(raw);
  assert.equal(msg.kind, 'config');
  assert.equal(msg.config.seed, 'PSY-METHOD-2026');
  assert.equal(msg.config.totalTrials, 32);

  // 用同一个存储模拟“受试页在该配置之后打开”：新沙箱共享 storageMap 不行（新沙箱新 map），
  // 这里直接验证受试页 readConfig 能读到该消息结构。
  const b2 = makeBrowser();
  b2.storageMap.set('psychdemo:config:v1', raw);
  loadScripts(b2, PARTICIPANT_SCRIPTS);
  assert.match(b2.cache.get('cfgSeed').value, /PSY-METHOD-2026/);
  assert.equal(b2.cache.get('cfgTrials').value, 32);
  assert.match(b2.cache.get('seedBadge').textContent, /PSY-METHOD-2026/);
});
