#!/usr/bin/env node
/*
 * 前端冒烟测试：用 Node 内置 vm + 最小 DOM 桩执行真实的 web/*.js，
 * 喂入由 Go 引擎生成并提交在 testdata/frontend 的 golden 视图，
 * 覆盖四个页面的主渲染路径与控制台交互（分支/退回/会话管理/图编辑）。
 *
 * 运行：node scripts/frontend-smoke.mjs   （无需 npm 依赖）
 * golden 视图是由 Go 引擎导出并提交在 testdata/frontend 的快照，
 * 与 internal/exam 的测试语义保持一致；前端改动后直接运行即可。
 */
import vm from 'node:vm';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(HERE, '..');
const WEB = path.join(REPO, 'web');
const GOLD = path.join(REPO, 'testdata', 'frontend');
const read = p => fs.readFileSync(p, 'utf8');
const consoleEnv = JSON.parse(read(path.join(GOLD, 'console-view.json')));
const rollbackEnv = JSON.parse(read(path.join(GOLD, 'rollback-view.json')));
const graphEnv = JSON.parse(read(path.join(GOLD, 'graph.json')));
const sessionsEnv = JSON.parse(read(path.join(GOLD, 'sessions.json')));

const failures = [];
const assert = (cond, msg) => { if (!cond) failures.push(msg); else console.log('  ✓ ' + msg); };
process.on('unhandledRejection', e => failures.push('unhandledRejection: ' + (e && e.stack || e)));

function makeEl(tag = 'div') {
  return {
    tagName: tag, _innerHTML: '', textContent: '', value: '', href: '', id: '',
    style: {}, dataset: {}, children: [], attributes: {},
    classList: { add() {}, remove() {}, contains() { return false; } },
    _listeners: {},
    set innerHTML(v) { this._innerHTML = String(v); },
    get innerHTML() { return this._innerHTML; },
    setAttribute(k, v) { this.attributes[k] = v; if (k === 'id') this.id = v; },
    getAttribute(k) { return (k in this.attributes) ? this.attributes[k] : null; },
    addEventListener(t, fn) { (this._listeners[t] ||= []).push(fn); },
    removeEventListener() {},
    appendChild(c) { this.children.push(c); return c; },
    remove() {},
    insertAdjacentHTML() {},
    querySelector() { const e = makeEl(); this.children.push(e); return e; },
    querySelectorAll() { return []; },
    closest() { return null; },
    focus() {}, click() {},
    requestFullscreen() { return Promise.resolve(); },
  };
}

function makeDocument() {
  const els = new Map();
  return {
    els,
    getElementById(id) {
      if (!els.has(id)) { const e = makeEl('div'); e.id = id; els.set(id, e); }
      return els.get(id);
    },
    createElement(tag) { return makeEl(tag); },
    createTextNode(t) { return { textContent: t }; },
    body: makeEl('body'),
    documentElement: makeEl('html'),
    _docListeners: {},
    addEventListener(t, fn) { (this._docListeners[t] ||= []).push(fn); },
    removeEventListener() {},
    querySelector() { return makeEl(); },
    querySelectorAll() { return []; },
    dispatch(type, ev) { (this._docListeners[type] || []).forEach(fn => fn(ev)); },
  };
}

function makeLocalStorage() {
  const m = new Map();
  return { getItem: k => (m.has(k) ? m.get(k) : null), setItem: (k, v) => m.set(k, String(v)), removeItem: k => m.delete(k) };
}

function makeFetch(calls) {
  return async function fetchMock(url, opts = {}) {
    const u = String(url);
    calls.push({ url: u, method: opts.method || 'GET', body: opts.body || null });
    const p = u.split('?')[0];
    let payload;
    if (p === '/api/graph') payload = graphEnv;
    else if (p === '/api/sessions') payload = sessionsEnv;
    else if (p.endsWith('/action')) {
      const body = JSON.parse(opts.body || '{}');
      if (body.op === 'back') payload = { ok: true, view: consoleEnv.view, backtrackReport: rollbackEnv.backtrackReport };
      else if (body.op === 'evidence') payload = { ok: true, view: consoleEnv.view, evidenceReport: { recorded: [], addedComps: [], addedCompNames: [], equivDuplicates: [] } };
      else payload = { ok: true, view: consoleEnv.view };
    } else if (p.startsWith('/api/sessions/')) {
      payload = consoleEnv;
    } else {
      return { ok: false, status: 404, async text() { return JSON.stringify({ ok: false, error: 'mock 404 ' + p }); } };
    }
    return { ok: true, status: 200, async text() { return JSON.stringify(payload); } };
  };
}

function runPage(pageFile, search = '?sid=golden') {
  const doc = makeDocument();
  const calls = [];
  const sandbox = {
    document: doc, localStorage: makeLocalStorage(),
    location: { search, href: 'http://127.0.0.1:8080/' + pageFile },
    fetch: makeFetch(calls),
    setInterval: () => 0, clearInterval: () => {},
    setTimeout, clearTimeout,
    performance, URLSearchParams, console, Date, Math, JSON, Object, Array, String, Number, Boolean,
    parseInt, parseFloat, isNaN, Promise, Error, RegExp, Map, Set, Symbol,
    Blob: class { constructor() {} }, URL: { createObjectURL: () => 'blob:mock', revokeObjectURL() {} },
    FileReader: class {},
  };
  sandbox.window = sandbox;
  const ctx = vm.createContext(sandbox);
  vm.runInContext(read(path.join(WEB, 'common.js')), ctx, { filename: 'common.js' });
  vm.runInContext(read(path.join(WEB, pageFile)), ctx, { filename: pageFile });
  return { doc, calls };
}

const wait = ms => new Promise(r => setTimeout(r, ms));
function allHTML(el) {
  let out = el._innerHTML || '';
  for (const c of el.children || []) out += '\n' + allHTML(c);
  return out;
}

// ---------- 控制台 ----------
console.log('\n[1] console.js 初始渲染（golden: Q07 等价对之后）');
{
  const { doc, calls } = runPage('console.js');
  await wait(400);
  assert(doc.getElementById('qTitle').textContent.includes('挂牌上锁'), '当前问题标题渲染为 Q07');
  assert(doc.getElementById('qCode').textContent === 'Q07', '题号角标 Q07');
  assert(doc.getElementById('qStem').textContent.includes('配电柜检修'), '题面渲染');
  assert(doc.getElementById('branches')._innerHTML.includes('data-advance="Q10"'), '分支按钮含 Q07→Q10');
  assert(doc.getElementById('trail')._innerHTML.split('data-back=').length - 1 === 3, '路径含 4 回合、3 个退回按钮');
  assert(doc.getElementById('coverage')._innerHTML.includes('安全规程'), '覆盖看板渲染能力点');
  assert(doc.getElementById('coverage')._innerHTML.includes('等价佐证'), '等价来源标记渲染');
  assert(doc.getElementById('plans')._innerHTML.includes('方案 1'), '方案列表渲染');
  assert(doc.getElementById('budgetPanel')._innerHTML.includes('实际已耗'), '预算面板渲染');
  assert(doc.getElementById('feed')._innerHTML.includes('evidence'), '操作流渲染');
  assert(doc.getElementById('compChecks')._innerHTML.includes('checked disabled'), '已登记能力点复选框锁定');
  assert(calls.some(c => c.url.includes('/api/sessions/golden')), '启动拉取会话状态');

  console.log('\n[2] 控制台点击分支 → advance');
  doc.dispatch('click', { target: { closest(sel) { if (sel === '[data-advance]') return { getAttribute: () => 'Q10' }; return null; } } });
  await wait(300);
  const advCall = calls.find(c => c.body && c.body.includes('"op":"advance"'));
  assert(!!advCall && advCall.body.includes('"to":"Q10"'), '分支点击发出 advance Q10');

  console.log('\n[3] 控制台点击退回 → back + 报告弹窗');
  const q01Round = consoleEnv.view.session.trail[0];
  doc.dispatch('click', { target: { closest(sel) { if (sel === '[data-back]') return { getAttribute: k => k === 'data-back' ? q01Round : null }; return null; } } });
  await wait(300);
  const backCall = calls.find(c => c.body && c.body.includes('"op":"back"'));
  assert(!!backCall && backCall.body.includes(q01Round), '退回点击发出 back 到 Q01 回合');
  const modalHTML = allHTML(doc.body);
  assert(modalHTML.includes('退回完成') && modalHTML.includes('已撤回'), '退回报告弹窗展示撤回明细');
  assert(modalHTML.includes('安全规程'), '弹窗展示共享保留能力点');

  console.log('\n[4] 会话管理弹窗');
  doc.getElementById('btnSessions')._listeners.click[0]();
  await wait(400);
  const bodyHTML = allHTML(doc.body);
  assert(bodyHTML.includes('从当前问题继续') && bodyHTML.includes('大屏演示学员'), '会话列表弹窗渲染已保存会话');
}

// ---------- 大屏 ----------
console.log('\n[5] screen.js 只渲染当前问题');
{
  const { doc } = runPage('screen.js');
  await wait(300);
  const cardHTML = doc.getElementById('card')._innerHTML;
  assert(cardHTML.includes('screen-stem') && cardHTML.includes('需要进入配电柜检修'), '大屏渲染 Q07 题面');
  assert(!cardHTML.includes('覆盖') && !cardHTML.includes('预算') && !cardHTML.includes('分支'), '大屏不出现覆盖/预算/分支信息');
}

// ---------- 回看 ----------
console.log('\n[6] replay.js 回合回看');
{
  const { doc } = runPage('replay.js');
  await wait(400);
  assert(doc.getElementById('timeline')._innerHTML.split('data-idx=').length - 1 === 4, '时间线渲染 4 个回合');
  assert(doc.getElementById('player')._innerHTML.includes('rp-stem') && doc.getElementById('player')._innerHTML.includes('挂牌'), '播放器渲染最后回合 Q07');
  assert(doc.getElementById('events')._innerHTML.includes('evidence'), '事件日志渲染');
  const tl = doc.getElementById('timeline');
  const handler = tl._listeners.click && tl._listeners.click[0];
  assert(typeof handler === 'function', '时间线点击监听已绑定');
  if (handler) {
    handler({ target: { closest: () => ({ getAttribute: () => '0' }) } });
    await wait(100);
    assert(doc.getElementById('player')._innerHTML.includes('请完整说一遍'), '切换到第 1 回合显示 Q01 题面');
  }
}

// ---------- 编辑页 ----------
console.log('\n[7] edit.js 图编辑');
{
  const { doc } = runPage('edit.js', '');
  await wait(400);
  const listHTML = doc.getElementById('cardList')._innerHTML;
  for (let i = 1; i <= 12; i++) {
    const id = 'Q' + String(i).padStart(2, '0');
    assert(listHTML.includes('data-card="' + id + '"'), '卡片列表含 ' + id);
  }
  assert(doc.getElementById('editor')._innerHTML.includes('每班开工前的设备点检流程'), '编辑器渲染 root Q01 题面');
  assert(doc.getElementById('compList')._innerHTML.split('data-comp-name=').length - 1 === 6, '能力点目录 6 项');
  const list = doc.getElementById('cardList');
  list._listeners.click[0]({ target: { closest: () => ({ dataset: { card: 'Q04' } }) } });
  await wait(100);
  assert(doc.getElementById('editor')._innerHTML.includes('电机外壳烫手'), '切换选中 Q04 后编辑器显示其题面');
  assert(doc.getElementById('editor')._innerHTML.includes('Q05'), 'Q04 分支编辑器渲染');
  doc.getElementById('btnAddCard')._listeners.click[0]();
  await wait(100);
  assert(doc.getElementById('cardList')._innerHTML.includes('data-card="Q13"'), '新增卡片 Q13 出现在列表');
}

console.log('\n========================================');
if (failures.length) {
  console.error('SMOKE_FAILED ' + failures.length + ' 项:');
  failures.forEach(f => console.error(' - ' + f));
  process.exit(1);
}
console.log('SMOKE_OK 所有前端冒烟断言通过');
