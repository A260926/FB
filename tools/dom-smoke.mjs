/*
 * 零依赖 DOM 冒烟工具：在 Node 的 vm 中用最小 DOM/SVG 桩加载 js/app.js，
 * 执行初始化、切换全部示例、跑完顺序预演，并模拟放置留桥 / 拖动顶点，
 * 以捕获真实浏览器里才会暴露的运行时引用错误与渲染拼接异常。
 *
 * 用法：node tools/dom-smoke.mjs
 * （正式的领域测试在 test/，由 `npm test` 运行；本工具只做应用层冒烟。）
 */
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const coreSrc = readFileSync(path.join(root, 'js', 'cutlab-core.js'), 'utf8');
const appSrc = readFileSync(path.join(root, 'js', 'app.js'), 'utf8');

let failures = 0;
const ok = (cond, msg) => {
  if (!cond) { failures++; console.error('  ✖ ' + msg); }
  else console.log('  ✓ ' + msg);
};

/* ---------- 最小 DOM 桩 ---------- */
class ClassList {
  constructor() { this.set = new Set(); }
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
class FakeEl {
  constructor(tag = 'div') {
    this.tagName = tag.toUpperCase();
    this.classList = new ClassList();
    this.dataset = {};
    this.style = {};
    this.attrs = {};
    this.listeners = {};
    this.value = '';
    this.textContent = '';
    this.innerHTML = '';
    this.hidden = false;
    this.checked = false;
    this.files = [];
    this.clientWidth = 1440;
    this.clientHeight = 900;
    this._rect = { left: 0, top: 0, width: 1440, height: 900 };
  }
  addEventListener(t, fn) { (this.listeners[t] ||= []).push(fn); }
  removeEventListener() {}
  dispatch(t, ev = {}) { for (const fn of this.listeners[t] || []) fn(ev); }
  setAttribute(k, v) { this.attrs[k] = String(v); }
  getAttribute(k) { return this.attrs[k] ?? null; }
  getBoundingClientRect() { return this._rect; }
  closest() { return null; }
  querySelector() { return new FakeEl(); }
  querySelectorAll() { return []; }
  cloneNode() { return new FakeEl('svg'); }
  appendChild() {} remove() {} focus() {} select() {} click() {}
}

const idRegistry = new Map();
const docListeners = {};
const toolButtons = ['select', 'bridge', 'zoom'].map((t) => {
  const b = new FakeEl('button');
  b.dataset.tool = t;
  return b;
});
const tabButtons = ['issues', 'tree', 'order', 'data'].map((t) => {
  const b = new FakeEl('button');
  b.dataset.tab = t;
  return b;
});
const fakeDoc = {
  body: new FakeEl('body'),
  activeElement: null,
  querySelector(sel) {
    if (sel.startsWith('#')) {
      const id = sel.slice(1);
      if (!idRegistry.has(id)) idRegistry.set(id, new FakeEl('div'));
      return idRegistry.get(id);
    }
    return new FakeEl();
  },
  querySelectorAll(sel) {
    if (sel === '.tool-btn') return toolButtons;
    if (sel === '.tab') return tabButtons;
    return [];
  },
  createElement() { return new FakeEl('a'); },
  addEventListener(t, fn) { (docListeners[t] ||= []).push(fn); },
};

const winListeners = {};
let rafCb = null;
const sandbox = {
  console,
  Math, JSON, Date, Promise, RegExp, Error, Object, Array, String, Number, Boolean, Map, Set, WeakMap,
  setTimeout: () => 0, clearTimeout: () => {},
  requestAnimationFrame: (fn) => { rafCb = fn; return 1; },
  cancelAnimationFrame: () => { rafCb = null; },
  performance: { now: () => simNow },
  ResizeObserver: class { observe() {} unobserve() {} disconnect() {} },
  navigator: { clipboard: null },
  URL: { createObjectURL: () => 'blob:stub', revokeObjectURL() {} },
  Blob: class { constructor(parts) { this.parts = parts; } },
  XMLSerializer: class { serializeToString() { return '<svg/>'; } },
  FileReader: class {},
  confirm: () => true,
  document: fakeDoc,
  addEventListener(t, fn) { (winListeners[t] ||= []).push(fn); },
  removeEventListener() {},
};
sandbox.window = sandbox;
sandbox.globalThis = sandbox;
vm.createContext(sandbox);

let simNow = 1000;
function pumpFrames(count) {
  for (let i = 0; i < count; i++) {
    simNow += 50;
    const cb = rafCb;
    rafCb = null;
    if (cb) cb(simNow);
  }
}
function winDispatch(type, ev) { for (const fn of winListeners[type] || []) fn(ev); }

/* ---------- 加载核心 + 应用 ---------- */
try {
  vm.runInContext(coreSrc, sandbox, { filename: 'cutlab-core.js' });
  ok(typeof sandbox.CutLab === 'object' && sandbox.CutLab.VERSION, '核心库在 vm 中加载并暴露 CutLab');
  vm.runInContext(appSrc, sandbox, { filename: 'app.js' });
  ok(true, 'app.js 初始化执行无异常（绑定事件、首屏示例渲染）');
} catch (e) {
  console.error(e);
  process.exit(1);
}

const svg = idRegistry.get('svg');
const presetSelect = idRegistry.get('presetSelect');
const playBtn = idRegistry.get('btnPlay');

ok(svg.innerHTML.includes('<g id="world"'), 'SVG 已生成 world 图层');
ok(svg.innerHTML.includes('kerf-layer'), '切缝图层已渲染');
ok(svg.innerHTML.includes('original-layer'), '原始轮廓图层已渲染');
ok(svg.innerHTML.includes('handle-vertex'), '选中轮廓的顶点手柄已渲染');
ok(svg.innerHTML.includes('handle-bridge'), '留桥手柄已渲染');
ok(idRegistry.get('pane-issues').innerHTML.includes('统计') || idRegistry.get('pane-issues').innerHTML.includes('校验通过') || idRegistry.get('pane-issues').innerHTML.includes('issue-card'), '检查面板已填充');
ok(idRegistry.get('pane-tree').innerHTML.includes('tree-row'), '轮廓树面板已填充');
ok(idRegistry.get('pane-order').innerHTML.includes('order-step'), '顺序面板已填充');

/* ---------- 切换全部示例 ---------- */
for (const id of ['narrow-slot', 'cross-seam', 'blank', 'sample', 'double-layer']) {
  try {
    presetSelect.dispatch('change', { target: { value: id } });
    const html = svg.innerHTML;
    ok(html.length > 2000 && html.includes('<g id="world"'), `示例 ${id} 渲染成功（SVG ${html.length} 字符）`);
    if (id === 'narrow-slot') {
      const issues = idRegistry.get('pane-issues').innerHTML;
      ok(issues.includes('slot-thin') && issues.includes('窄槽'), '窄槽示例问题面板指向 slot-thin');
    }
    if (id === 'cross-seam') {
      ok(svg.innerHTML.includes('b-seam'), '跨接缝留桥 b-seam 出现在画布');
    }
  } catch (e) {
    failures++;
    console.error(`  ✖ 示例 ${id} 渲染异常:`, e);
  }
}

/* ---------- 顺序预演完整跑一遍（双层示例） ---------- */
presetSelect.dispatch('change', { target: { value: 'double-layer' } });
try {
  playBtn.dispatch('click', {}); // togglePlay -> playing
  pumpFrames(900); // 每帧 50ms，足够跑完 ~30s 教学时长
  ok(true, '播放循环跑完全部步骤无异常');
  const label = idRegistry.get('playLabel').textContent;
  ok(label.includes('完成') || idRegistry.get('btnPlay').textContent === '▶', '预演结束状态正确（label="' + label + '"）');
  ok(svg.innerHTML.includes('class="cutter"') || svg.innerHTML.includes('cutter-ring'), '预演切刀已渲染');
  // 单步 + 进度
  idRegistry.get('btnStepFwd').dispatch('click', {});
  const range = idRegistry.get('playRange');
  range.value = '420';
  range.dispatch('input', { target: range });
  ok(true, '单步/进度拖动无异常');
  // 反转走刀
  const rev = idRegistry.get('reverseToggle');
  rev.checked = true;
  rev.dispatch('change', { target: rev });
  ok(svg.innerHTML.includes('cutter'), '反转走刀后切刀仍渲染且无异常');
} catch (e) {
  failures++;
  console.error('  ✖ 预演交互异常:', e);
}

/* ---------- 画布指针：平移 / 放桥 / 拖顶点 ---------- */
function pointerEvent(clientX, clientY, target, button = 0) {
  return { button, clientX, clientY, target: target || svg, preventDefault() {}, stopPropagation() {} };
}
try {
  // 空白拖动平移
  svg.dispatch('pointerdown', pointerEvent(700, 400, svg));
  winDispatch('pointermove', pointerEvent(720, 410, svg));
  winDispatch('pointerup', pointerEvent(720, 410, svg));
  ok(true, '空白拖拽平移无异常');

  // 切换到放桥工具（触发工具按钮的 click 监听）
  toolButtons[1].dispatch('click', {});
  const bridgeCountBefore = (idRegistry.get('pane-tree').innerHTML.match(/data-bridge-len/g) || []).length;
  // 点击 outer 底边中点 (90,10) 在当前相机下的屏幕位置（fitAll 拟合参数 k≈5.76, tx≈202, ty≈853）
  const sx = 5.76 * 90 + 202;
  const sy = -5.76 * 10 + 853;
  svg.dispatch('pointerdown', pointerEvent(sx, sy, svg));
  winDispatch('pointerup', pointerEvent(sx, sy, svg));
  const bridgeCountAfter = (idRegistry.get('pane-tree').innerHTML.match(/data-bridge-len/g) || []).length;
  ok(bridgeCountAfter === bridgeCountBefore + 1, `点击边后留桥数量 ${bridgeCountBefore} -> ${bridgeCountAfter}`);

  // 拖动顶点手柄（构造带 dataset 的目标）
  const handleTarget = { closest: (sel) => (sel === '[data-handle]' ? { dataset: { handle: 'vertex', contour: 'outer', index: '0' } } : null) };
  svg.dispatch('pointerdown', pointerEvent(300, 700, handleTarget));
  winDispatch('pointermove', pointerEvent(360, 720, handleTarget));
  winDispatch('pointerup', pointerEvent(360, 720, handleTarget));
  ok(svg.innerHTML.includes('<g id="world"'), '拖动顶点后重渲染无异常');
} catch (e) {
  failures++;
  console.error('  ✖ 指针交互异常:', e);
}

/* ---------- JSON 应用与导出 ---------- */
try {
  const json = JSON.stringify({
    kerf: 3,
    contours: [{
      id: 't', name: '测试件',
      segments: [
        { kind: 'line', a: { x: 0, y: 0 }, b: { x: 60, y: 0 } },
        { kind: 'arc', c: { x: 60, y: 15 }, r: 15, a0: -90, a1: 0, angleUnit: 'deg', sweep: 1 },
        { kind: 'line', a: { x: 75, y: 15 }, b: { x: 75, y: 60 } },
        { kind: 'line', a: { x: 75, y: 60 }, b: { x: 0, y: 60 } },
        { kind: 'line', a: { x: 0, y: 60 }, b: { x: 0, y: 0 } },
      ],
    }],
    bridges: [{ id: 'bj', contourId: 't', x: 30, y: 0, len: 3 }],
  });
  idRegistry.get('jsonArea').value = json;
  idRegistry.get('btnApplyJson').dispatch('click', {});
  ok(svg.innerHTML.includes('测试件'), '应用自定义 JSON 后画布渲染该轮廓');
  idRegistry.get('btnExportJson').dispatch('click', {});
  idRegistry.get('btnCopyList').dispatch('click', {});
  idRegistry.get('btnExportSvg').dispatch('click', {});
  ok(true, '导出 JSON / 清单 / SVG 按钮流程无异常（剪贴板在桩中为空，走兜底）');
} catch (e) {
  failures++;
  console.error('  ✖ JSON/导出异常:', e);
}

console.log(failures === 0 ? '\nDOM_SMOKE_OK' : `\nDOM_SMOKE_FAILED (${failures})`);

/* 可选：把真实渲染产物落盘为独立 SVG，供目视检查/转换 */
if (process.env.DUMP_SVG_DIR) {
  const dir = process.env.DUMP_SVG_DIR;
  mkdirSync(dir, { recursive: true });
  for (const id of ['double-layer', 'narrow-slot', 'cross-seam']) {
    presetSelect.dispatch('change', { target: { value: id } });
    const out = `<svg xmlns="http://www.w3.org/2000/svg" width="1440" height="900" viewBox="0 0 1440 900">${svg.innerHTML}</svg>`;
    writeFileSync(path.join(dir, `cutlab-${id}.svg`), out);
  }
  console.log('SVG_DUMPED ' + dir);
}

process.exit(failures === 0 ? 0 : 1);
