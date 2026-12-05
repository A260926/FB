/* 零依赖 DOM 冒烟 harness（开发/CI 工具，不属于应用运行时）。
 * 用法: node tools/smoke-dom.mjs [repoRoot]
 * 用极简 fake DOM + vm 按 index.html 的脚本顺序加载全部源码，
 * 驱动 rAF 主循环、多来源持有、材料播放、验证按钮、重绑横幅与设置接线。
 * 真实浏览器验证请运行 `npm run serve` 后打开 http://127.0.0.1:8080/
 * 或用无头浏览器打开 tests/browser-tests.html。
 */
import vm from 'node:vm';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const REPO = process.argv[2] || path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const read = (p) => fs.readFileSync(path.join(REPO, p), 'utf8');

let failures = 0;
const check = (cond, msg) => {
  if (!cond) { failures++; console.error('ASSERT FAIL:', msg); }
  else console.log('  ok -', msg);
};

/* ---------------- 极简 DOM ---------------- */
class FakeNode {
  constructor() { this.parentNode = null; this.nodeType = 1; }
}
class FakeText extends FakeNode {
  constructor(text) { super(); this.nodeType = 3; this.textContent = text; }
}
class ClassList {
  constructor(el) { this.el = el; this.set = new Set(); }
  _sync() { this.el._attrs.class = Array.from(this.set).join(' '); }
  add(...c) { c.forEach((x) => x && this.set.add(x)); this._sync(); }
  remove(...c) { c.forEach((x) => this.set.delete(x)); this._sync(); }
  toggle(c, force) {
    const has = this.set.has(c);
    const on = force == null ? !has : !!force;
    if (on) this.add(c); else this.remove(c);
    return on;
  }
  contains(c) { return this.set.has(c); }
}
const canvasCtxMock = () => new Proxy({}, {
  get() { return () => {}; },
  set() { return true; }
});
class FakeElement extends FakeNode {
  constructor(tag) {
    super();
    this.tagName = tag.toUpperCase();
    this.children = [];
    this._attrs = {};
    this.dataset = {};
    this.classList = new ClassList(this);
    this.style = new Proxy({}, {
      get(t, k) { if (k === 'setProperty') return (p, v) => { t[p] = v; }; return t[k] ?? ''; },
      set(t, k, v) { t[k] = v; return true; }
    });
    this._listeners = {};
    this._text = '';
    this.value = '';
    this.width = 300; this.height = 150;
    this.clientWidth = 900; this.clientHeight = 300;
    this._ctx = null;
  }
  get textContent() {
    if (this._text) return this._text;
    return this.children.map((c) => (c instanceof FakeText ? c.textContent : c.textContent)).join('');
  }
  set textContent(v) {
    this._text = String(v);
    this.children = [];
  }
  get innerHTML() { return this._innerHTML ?? ''; }
  set innerHTML(v) { this._innerHTML = String(v); this.children = []; }
  set className(v) { this._attrs.class = String(v); this.classList.set = new Set(String(v).split(/\s+/).filter(Boolean)); }
  get className() { return this._attrs.class || ''; }
  setAttribute(k, v) {
    this._attrs[k] = String(v);
    if (k === 'class') this.classList.set = new Set(String(v).split(/\s+/).filter(Boolean));
    if (k.startsWith('data-')) this.dataset[cam(k.slice(5))] = String(v);
  }
  getAttribute(k) {
    if (k in this._attrs) return this._attrs[k];
    if (k.startsWith('data-')) return this.dataset[cam(k.slice(5))] ?? null;
    return null;
  }
  hasAttribute(k) { return k in this._attrs || (k.startsWith('data-') && cam(k.slice(5)) in this.dataset); }
  appendChild(c) {
    if (c.parentNode) c.parentNode.removeChild(c);
    c.parentNode = this;
    this.children.push(c);
    return c;
  }
  removeChild(c) {
    const i = this.children.indexOf(c);
    if (i >= 0) this.children.splice(i, 1);
    c.parentNode = null;
    return c;
  }
  remove() { if (this.parentNode) this.parentNode.removeChild(this); }
  prepend(c) { if (c.parentNode) c.parentNode.removeChild(c); c.parentNode = this; this.children.unshift(c); }
  addEventListener(t, fn) { (this._listeners[t] ||= []).push(fn); }
  emit(t, ev = {}) { for (const fn of (this._listeners[t] || []).slice()) fn(ev); }
  getContext() { return (this._ctx ||= canvasCtxMock()); }
  getBoundingClientRect() { return { width: this.clientWidth, height: this.clientHeight, left: 0, top: 0, right: this.clientWidth, bottom: this.clientHeight }; }
  setPointerCapture() {} releasePointerCapture() {} focus() {} click() { this.emit('click', { preventDefault() {}, target: this }); }
  querySelector(sel) { return queryAll(this, sel)[0] || null; }
  querySelectorAll(sel) { return queryAll(this, sel); }
}
function cam(s) { return s.replace(/-([a-z])/g, (_, c) => c.toUpperCase()); }

/* ---------------- 极简 HTML 解析 ---------------- */
const VOID = new Set(['meta', 'link', 'input', 'br', 'hr', 'img', 'source', 'wbr']);
function parseHTML(html) {
  const root = new FakeElement('#root');
  const stack = [root];
  const tagRe = /<\/?([a-zA-Z][\w-]*)((?:\s+[^\s>\/=]+(?:\s*=\s*(?:"[^"]*"|'[^']*'|[^\s>]+))?)*)\s*(\/?)>/g;
  let last = 0; let m;
  while ((m = tagRe.exec(html))) {
    const text = html.slice(last, m.index);
    if (text && text.trim() && stack.length) stack[stack.length - 1].appendChild(new FakeText(text));
    last = tagRe.lastIndex;
    const raw = m[0];
    if (raw.startsWith('</')) {
      for (let i = stack.length - 1; i > 0; i--) if (stack[i].tagName === m[1].toUpperCase()) { stack.length = i; break; }
      continue;
    }
    const el = new FakeElement(m[1]);
    const attrStr = m[2] || '';
    const attrRe = /([\w-]+)(?:\s*=\s*("[^"]*"|'[^']*'|[^\s>]+))?/g;
    let am;
    while ((am = attrRe.exec(attrStr))) {
      let val = am[2];
      if (val != null) val = val.replace(/^["']|["']$/g, '');
      el.setAttribute(am[1], val == null ? '' : val);
    }
    stack[stack.length - 1].appendChild(el);
    if (!VOID.has(m[1].toLowerCase()) && m[3] !== '/') stack.push(el);
  }
  return root;
}

/* ---------------- 选择器引擎 ---------------- */
function allElements(root) {
  const out = [];
  const walk = (n) => { for (const c of n.children) { if (c instanceof FakeElement) { out.push(c); walk(c); } } };
  walk(root);
  return out;
}
function matchSimple(el, tok) {
  let rest = tok;
  let tag = null;
  const tagM = /^[a-zA-Z][\w-]*/.exec(rest);
  if (tagM) { tag = tagM[0].toUpperCase(); rest = rest.slice(tagM[0].length); }
  if (tag && el.tagName !== tag) return false;
  const re = /([#.][\w-]+|\[[^\]]+\])/g;
  let mm;
  while ((mm = re.exec(rest))) {
    const s = mm[1];
    if (s.startsWith('#')) { if (el.getAttribute('id') !== s.slice(1)) return false; }
    else if (s.startsWith('.')) { if (!el.classList.contains(s.slice(1))) return false; }
    else if (s.startsWith('[')) {
      const inner = s.slice(1, -1);
      const eq = inner.indexOf('=');
      if (eq < 0) { if (!el.hasAttribute(inner)) return false; }
      else {
        const name = inner.slice(0, eq).trim();
        const val = inner.slice(eq + 1).trim().replace(/^["']|["']$/g, '');
        if (el.getAttribute(name) !== val) return false;
      }
    }
  }
  return true;
}
function queryAll(root, sel) {
  const tokens = sel.trim().split(/\s+/);
  return allElements(root).filter((el) => {
    let cur = el; let ti = tokens.length - 1;
    if (!matchSimple(cur, tokens[ti])) return false;
    ti--;
    while (ti >= 0) {
      let found = null;
      let p = cur.parentNode;
      while (p && p !== root.parentNode) { if (p instanceof FakeElement && matchSimple(p, tokens[ti])) { found = p; break; } p = p.parentNode; }
      if (!found) return false;
      cur = found; ti--;
    }
    return true;
  });
}

/* ---------------- 组装 vm 环境 ---------------- */
const html = read('index.html');
const docRoot = parseHTML(html);
const document = {
  documentElement: docRoot,
  querySelector: (s) => queryAll(docRoot, s)[0] || null,
  querySelectorAll: (s) => queryAll(docRoot, s),
  createElement: (t) => new FakeElement(t),
  createTextNode: (t) => new FakeText(t),
  addEventListener() {}, removeEventListener() {},
  activeElement: null,
  body: queryAll(docRoot, 'body')[0] || docRoot
};
/* 让 vm 上下文全局本身充当 window（与真实浏览器一致：window === globalThis） */
const windowListeners = {};
let rafCb = null; let rafId = 0;
const storage = (() => { const m = new Map(); return { getItem: (k) => (m.has(k) ? m.get(k) : null), setItem: (k, v) => m.set(k, String(v)), removeItem: (k) => m.delete(k) }; })();
const sandbox = {
  devicePixelRatio: 1,
  innerWidth: 1400, innerHeight: 900,
  addEventListener: (t, fn) => { (windowListeners[t] ||= []).push(fn); },
  removeEventListener() {},
  dispatchEvent(t, ev) { for (const fn of (windowListeners[t] || []).slice()) fn(ev); },
  requestAnimationFrame: (cb) => { rafCb = cb; return ++rafId; },
  cancelAnimationFrame: () => {},
  localStorage: storage,
  navigator: { userAgent: 'node-smoke', getGamepads: undefined },
  fetch: () => Promise.reject(new Error('offline-smoke')),
  URL, Blob: class {}, FileReader: class {},
  console, setTimeout, clearTimeout, setInterval, clearInterval,
  performance: globalThis.performance,
  document,
  Node: FakeNode, Element: FakeElement, HTMLElement: FakeElement, Text: FakeText
};
sandbox.window = sandbox;
sandbox.self = sandbox;
sandbox.globalThis = sandbox;
vm.createContext(sandbox);
const dispatchWindow = (t, ev) => sandbox.dispatchEvent(t, ev);

const scriptSrcs = queryAll(docRoot, 'script[src]').map((s) => s.getAttribute('src'));
console.log('加载脚本:', scriptSrcs.length, '个');
for (const src of scriptSrcs) {
  try { vm.runInContext(read(src), sandbox, { filename: src }); }
  catch (err) { console.error('脚本执行失败:', src, '\n', err); process.exit(1); }
}
await new Promise((r) => setTimeout(r, 120));

let now = 1000;
function frames(n, step = 16) {
  for (let i = 0; i < n; i++) {
    now += step;
    const cb = rafCb; rafCb = null;
    if (cb) cb(now);
  }
}
frames(5);

const $ = (s) => document.querySelector(s);
const $$ = (s) => document.querySelectorAll(s);

console.log('\n== DOM 渲染断言 ==');
check($$('#lampPanel .lamp').length === 4, '动作灯面板渲染 4 盏灯（实际 ' + $$('#lampPanel .lamp').length + '）');
check($$('#bindingTable .bind-row').length === 8, '绑定表渲染 8 行动作（实际 ' + $$('#bindingTable .bind-row').length + '）');
check($$('#materialCards .material-card').length === 4, '材料卡渲染 4 张（实际 ' + $$('#materialCards .material-card').length + '）');
check($$('#inputGraph .gnode').length === 8, '输入图渲染 8 个节点（实际 ' + $$('#inputGraph .gnode').length + '）');
check($$('#compass [data-dir]').length === 8, '罗盘方向箭头 8 个（实际 ' + $$('#compass [data-dir]').length + '）');
check($$('#selftestList .st-case').length === 16, '自检渲染 16 条用例（实际 ' + $$('#selftestList .st-case').length + '）');
check($('#selftestSummary').textContent.includes('通过 16/16'), '自检汇总 通过 16/16：' + $('#selftestSummary').textContent);
check($$('#vDpad .v-dbtn').length === 4 && $$('#vButtons .v-abtn').length === 4, '虚拟面板控件齐全');
check(typeof sandbox.TrainingStation === 'object' && !!sandbox.station, '自动化钩子已暴露');

console.log('\n== 多来源同按 / 释放（真实 app 主循环） ==');
const st = sandbox.station;
sandbox.TrainingStation.press('keyboard:k');
frames(3);
check(st.isActionHeld('actionA'), '按下 keyboard:k 后 actionA 激活');
const lampA = document.querySelector('#lampPanel [data-action="actionA"]');
check(lampA.classList.contains('on'), '灯 A DOM 加 on 类');
// 虚拟按钮走真实 DOM 指针事件（虚拟面板 Feed 每帧上报该来源，不能用 manual 注入同 ID）
const vBtnA = $('[data-vaction="actionA"]');
vBtnA.emit('pointerdown', { pointerId: 1, preventDefault() {} });
frames(3);
check(st.actionSources('actionA').length === 2, '键盘+虚拟双来源持有（' + JSON.stringify(st.actionSources('actionA')) + '）');
check(lampA.classList.contains('on'), '双来源时灯 A 亮');
vBtnA.emit('pointerup', {});
frames(3);
check(st.isActionHeld('actionA') && st.actionSources('actionA').join() === 'keyboard:k', '松开虚拟按钮后键盘维持灯 A（' + JSON.stringify(st.actionSources('actionA')) + '）');
check(lampA.classList.contains('on'), '灯 A 仍亮');
sandbox.TrainingStation.release('keyboard:k');
frames(3);
check(!st.isActionHeld('actionA'), '键盘松开后全部来源释放，灯 A 灭');
check(!lampA.classList.contains('on'), '灯 A DOM 移除 on');

console.log('\n== 重绑横幅 + Esc ==');
st.beginRebind('actionB', { acceptKinds: ['button'] });
frames(2);
check(!$('#rebindBanner').classList.contains('hidden'), '重绑开始后横幅显示');
check($('#rebindText').textContent.includes('动作灯 B'), '横幅文案含动作名：' + $('#rebindText').textContent.slice(0, 40));
dispatchWindow('keydown', { key: 'Escape', preventDefault() {} });
check(!st.rebind.active && $('#rebindBanner').classList.contains('hidden'), 'Esc 取消重绑并隐藏横幅');

console.log('\n== 材料播放端到端（slot-reuse） ==');
const slotSc = sandbox.TS.Scenarios.SCENARIOS.find((s) => s.id === 'slot-reuse');
sandbox.TrainingStation.app.startMaterial(slotSc);
check(!$('#materialBanner').classList.contains('hidden'), '材料横幅显示');
frames(42, 100);
await new Promise((r) => setTimeout(r, 60));
const slotCard = document.querySelector('[data-id="slot-reuse"]');
const passChecks = queryAll(slotCard, '.mc-check.pass').length;
const failChecks = queryAll(slotCard, '.mc-check.fail').length;
check(passChecks === 7 && failChecks === 0, `槽位复用播放断言 7 过 0 败（pass=${passChecks} fail=${failChecks}）`);
check($('#materialBanner').textContent.includes('槽位复用'), '横幅文案为当前材料');
sandbox.TrainingStation.app.exitMaterial();
check($('#materialBanner').classList.contains('hidden'), '退出材料后横幅隐藏');

console.log('\n== 材料卡“运行验证”按钮（multi-source） ==');
const msCard = document.querySelector('[data-id="multi-source"]');
const verifyBtn = allElements(msCard).find((e) => e.tagName === 'BUTTON' && e.textContent.includes('运行验证'));
check(!!verifyBtn, '找到运行验证按钮');
verifyBtn.emit('click', { preventDefault() {}, target: verifyBtn });
await new Promise((r) => setTimeout(r, 80));
const msPass = queryAll(msCard, '.mc-check.pass').length;
const msFail = queryAll(msCard, '.mc-check.fail').length;
check(msPass === 4 && msFail === 0, `多来源验证 4 过 0 败（pass=${msPass} fail=${msFail}）`);

console.log('\n== 教员设置接线 ==');
const dz = $('#deadzoneRange');
dz.value = '30';
dz.emit('input', { target: dz });
check(Math.abs(st.options.deadzone - 0.3) < 1e-9, '死区滑块写入 0.3（实际 ' + st.options.deadzone + '）');
const swapBtn = $('#swapXYBtn');
swapBtn.emit('click', {});
check(st.options.swapXY === true && swapBtn.getAttribute('aria-pressed') === 'true', '交换 X/Y 切换');
$('#resetSettingsBtn').emit('click', {});
check(st.options.deadzone === 0.18 && st.options.swapXY === false, '恢复默认生效');

console.log('\n== 模拟接入按钮 ==');
$('#simConnectBtn').emit('click', {});
check(st.devices.list().some((s) => s.kind === 'simulated'), '创建模拟手柄会话');
frames(2);
check($$('#realPadList .pad-card').length >= 1, '设备列表渲染卡片');

console.log(`\n${failures === 0 ? 'SMOKE_DOM_OK' : 'SMOKE_DOM_FAILURES=' + failures}`);
process.exit(failures === 0 ? 0 : 1);
