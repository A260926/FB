'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const Engine = require('../js/engine.js');
const Participant = require('../js/participant.js');

/* ---------------- 假 DOM：只实现控制器用到的表面 ---------------- */

function makeCtx() {
  const puts = [];
  return {
    puts,
    createImageData(w, h) { return { width: w, height: h, data: new Uint8ClampedArray(w * h * 4) }; },
    putImageData(img) { puts.push(img); }
  };
}

function makeCanvas() {
  const ctx = makeCtx();
  return {
    width: 0, height: 0,
    _ctx: ctx,
    getContext() { return ctx; }
  };
}

function makeEl() {
  return {
    textContent: '', innerHTML: '', value: '', disabled: false,
    style: {}, dataset: {},
    classList: { toggle() {}, add() {}, remove() {}, contains() { return false; } },
    setAttribute() {}, getAttribute() { return null; },
    addEventListener() {}, removeEventListener() {},
    click() {}, appendChild() {}, remove() {}
  };
}

function makeEls() {
  const els = {};
  ['canvasL', 'canvasR'].forEach((id) => { els[id] = makeCanvas(); });
  ['patchL', 'patchR', 'trialCounter', 'stairBadge', 'phaseHint', 'windowWrap',
    'windowBarFill', 'windowTime', 'feedback', 'startOverlay', 'pauseOverlay',
    'finishOverlay', 'pauseTitle', 'pauseText', 'finishSummary', 'btnPause',
    'seedBadge', 'feed', 'stairCardA', 'stairCardB'].forEach((id) => { els[id] = makeEl(); });
  els.windowBarFill = makeEl(); // style.width 可写
  return { els, ctxL: els.canvasL._ctx, ctxR: els.canvasR._ctx };
}

function keyEvent(key, timeStamp, extra) {
  return Object.assign({
    key, timeStamp, repeat: false, target: null,
    preventDefault() { this._prevented = true; }
  }, extra || {});
}

/* ---------------- 页面事件归属（核心验收） ---------------- */

test('真实 keyHandler 路径：上一试次迟到按键被拒，新试次只接受窗口内事件', () => {
  const session = new Engine.Session({
    seed: 'page-event-attribution', totalTrials: 4,
    responseWindowMs: 2000, gapMs: 800, catchEvery: 0, textureSize: 64
  });
  const { els, ctxL, ctxR } = makeEls();
  const ctrl = Participant.createParticipantController({ session, els, env: { storage: null } });

  session.start(0, { frame: 1 });
  ctrl.sync(0);
  // 首次呈现确实把两块纹理画到了各自 Canvas
  assert.equal(ctxL.puts.length, 1);
  assert.equal(ctxR.puts.length, 1);
  assert.equal(ctxL.puts[0].data.length, 64 * 64 * 4);

  // 1) T1 窗口 [0,2000]：一个 t=2000 的按键先泵送到期 → T1 超时，事件归为上一试次迟到
  const late = ctrl.keyHandler(keyEvent('ArrowLeft', 2000));
  assert.ok(late && late.accepted === false);
  assert.equal(late.code, 'late_for_previous_trial');
  assert.equal(session.current.id, 'T0001');
  assert.equal(session.current.status, 'timeout');
  assert.equal(session.current.response, null);
  assert.ok(keyEvent('ArrowLeft', 2000).preventDefault !== undefined);

  // 2) 帧泵把间隙推过（gapEndsAt = 2000 + 800 = 2800）→ T2 新窗口 [2800,4800]
  session.tick(2800, { frame: 2 });
  const t2 = session.current;
  assert.equal(t2.id, 'T0002');
  assert.equal(t2.staircaseId, 'B');
  assert.equal(t2.windows[0].openedAt, 2800);

  // 3) 携带旧时间戳的“上一试次按键”在新窗口期间到达 → 拒绝，且不碰 T2
  const stale = ctrl.keyHandler(keyEvent('ArrowRight', 2050));
  assert.equal(stale.accepted, false);
  assert.equal(stale.code, 'event_before_window');
  assert.equal(t2.response, null);

  // 4) 长按自动重复被页面处理器直接忽略（不产生输入记录）
  const tracesBeforeRepeat = session.inputTrace.length;
  const repeatRet = ctrl.keyHandler(keyEvent('ArrowLeft', 3000, { repeat: true }));
  assert.equal(repeatRet, undefined);
  assert.equal(session.inputTrace.length, tracesBeforeRepeat);

  // 5) 新窗口内、时间戳合法的真实按键归属 T2 并采纳
  const validKey = t2.sideBright === 'L' ? 'ArrowLeft' : 'ArrowRight';
  const ok = ctrl.keyHandler(keyEvent(validKey, 3000));
  assert.equal(ok.accepted, true);
  assert.equal(ok.trialId, 'T0002');
  assert.equal(t2.response.source, 'key');
  assert.equal(t2.response.key, validKey);
  assert.equal(t2.response.windowToken, 'T0002#W1');

  // 6) 归属拒绝全部留痕在 inputTrace 与日志中
  const rejectedCodes = session.inputTrace
    .filter((t) => t.result && t.result.startsWith('rejected'))
    .map((t) => t.result);
  assert.deepEqual(rejectedCodes, ['rejected:late_for_previous_trial', 'rejected:event_before_window']);
  assert.ok(session.log.some((e) => e.kind === 'input_rejected' && e.trialId === 'T0001'));
});

test('点击纹理的指针事件走同一归属入口，时间戳来自事件对象', () => {
  const session = new Engine.Session({
    seed: 'pointer-attribution', totalTrials: 2, responseWindowMs: 2000, gapMs: 100, textureSize: 32
  });
  const { els } = makeEls();
  const ctrl = Participant.createParticipantController({ session, els, env: { storage: null } });
  session.start(0, { frame: 1 });

  // 模拟 canvas/按钮 click 事件（浏览器会带 timeStamp）
  const res = ctrl.choose('L', { timeStamp: 500, source: 'pointer' });
  assert.equal(res.accepted, true);
  assert.equal(session.current.response.source, 'pointer');
  assert.equal(session.current.response.choice, 'L');
  // 间隙中（gapEnds = 500 + 100 = 600）的点击不归属任何试次
  const duringGap = ctrl.choose('R', { timeStamp: 550 });
  assert.equal(duringGap.accepted, false);
  assert.equal(duringGap.code, 'input_during_gap');
  // 越过间隙后，时钟泵会推进到 T2；此时窗口内点击归属 T2
  const next = ctrl.choose(session.current.sideBright, { timeStamp: 700 });
  assert.equal(next.accepted, true);
  assert.equal(next.trialId, 'T0002');
});

test('焦点在输入框时方向键不触发作答（避免改种子时误答）', () => {
  const session = new Engine.Session({ seed: 'focus', totalTrials: 2 });
  const { els } = makeEls();
  const ctrl = Participant.createParticipantController({ session, els, env: { storage: null } });
  session.start(0, { frame: 1 });
  const before = session.inputTrace.length;
  const ret = ctrl.keyHandler(keyEvent('ArrowLeft', 100, { target: { tagName: 'INPUT' } }));
  assert.equal(ret, undefined);
  assert.equal(session.inputTrace.length, before);
  assert.equal(session.current.response, null);
});

test('控制器暂停/继续动作驱动引擎并刷新覆盖层状态', () => {
  const session = new Engine.Session({ seed: 'ctrl-pause', totalTrials: 2, responseWindowMs: 4000 });
  const { els } = makeEls();
  const ctrl = Participant.createParticipantController({ session, els, env: { storage: null, now: () => 1000 } });
  ctrl.start();
  assert.equal(session.phase, Engine.PHASE.RESPONDING);
  ctrl.pause();
  assert.equal(session.phase, Engine.PHASE.PAUSED);
  // 暂停时按键被拒
  const r = ctrl.keyHandler(keyEvent('ArrowLeft', 1100));
  assert.equal(r.accepted, false);
  assert.equal(r.code, 'paused');
  // 继续 → 重新呈现（引擎层语义），控制器同步
  ctrl.resume();
  assert.equal(session.phase, Engine.PHASE.RESPONDING);
  assert.equal(session.current.presentations.length, 2);
  assert.equal(session.current.windows.length, 2);
});

test('载入会话 JSON 后控制器替换会话，可从断点继续', () => {
  // 保存一个“正在作答中”的 T1（窗口 [0,4000]），载入后应落到 paused/responding
  const session = new Engine.Session({ seed: 'ctrl-load', totalTrials: 4, catchEvery: 0, responseWindowMs: 4000 });
  session.start(0, { frame: 1 });
  const json = JSON.stringify(session.toJSON());

  const { els } = makeEls();
  // 注入固定时钟：恢复后新窗口从 5000 开始、截止 9000
  const ctrl = Participant.createParticipantController({
    session: new Engine.Session({ seed: 'placeholder', totalTrials: 1 }),
    els, env: { storage: null, now: () => 5000 }
  });
  const loaded = ctrl.loadSessionJSON(json);
  assert.equal(loaded.trials.length, 1);
  assert.equal(ctrl.session.phase, Engine.PHASE.PAUSED);
  assert.equal(ctrl.session.pausedFrom, Engine.PHASE.RESPONDING);
  ctrl.resume();
  assert.equal(loaded.current.presentations.length, 2);
  assert.equal(loaded.current.windows[1].openedAt, 5000);
  const r = ctrl.choose(loaded.current.sideBright, { timeStamp: 5100 });
  assert.equal(r.accepted, true);
  assert.equal(r.trialId, 'T0001');
  assert.equal(loaded.current.response.windowToken, 'T0001#W2');
});

/* ---------------- HTML 接线完整性：JS 引用的 id 必须存在 ---------------- */

test('participant.html / instructor.html 包含控制器引用的全部元素 id', () => {
  const root = path.join(__dirname, '..');
  function htmlIds(file) {
    const html = fs.readFileSync(path.join(root, file), 'utf8');
    return new Set(Array.from(html.matchAll(/id="([A-Za-z0-9_-]+)"/g), (m) => m[1]));
  }
  function referencedIds(jsFile) {
    const js = fs.readFileSync(path.join(root, 'js', jsFile), 'utf8');
    const ids = new Set();
    for (const m of js.matchAll(/\$\('([A-Za-z0-9_]+)'\)/g)) ids.add(m[1]);
    for (const m of js.matchAll(/getElementById\('([A-Za-z0-9_]+)'\)/g)) ids.add(m[1]);
    return ids;
  }
  for (const [html, js] of [['participant.html', 'participant.js'], ['instructor.html', 'instructor.js']]) {
    const ids = htmlIds(html);
    const refs = referencedIds(js);
    const missing = [...refs].filter((id) => !ids.has(id));
    assert.deepEqual(missing, [], js + ' 引用了 ' + html + ' 中不存在的 id: ' + missing.join(', '));
  }
});

test('三个页面都引用了共享样式且脚本按依赖顺序加载', () => {
  const root = path.join(__dirname, '..');
  for (const page of ['index.html', 'participant.html', 'instructor.html']) {
    const html = fs.readFileSync(path.join(root, page), 'utf8');
    assert.match(html, /css\/app\.css/, page + ' 缺少样式');
    assert.match(html, /<html lang="zh-CN">/, page + ' 缺少中文语言声明');
  }
  const p = fs.readFileSync(path.join(root, 'participant.html'), 'utf8');
  const order = ['js/rng.js', 'js/engine.js', 'js/texture.js', 'js/bus.js', 'js/participant.js']
    .map((s) => p.indexOf('src="' + s + '"'));
  assert.ok(order.every((i) => i >= 0), '受试页缺少脚本');
  assert.deepEqual(order, [...order].sort((a, b) => a - b), '脚本加载顺序错误');

  const i = fs.readFileSync(path.join(root, 'instructor.html'), 'utf8');
  const iorder = ['js/rng.js', 'js/engine.js', 'js/texture.js', 'js/bus.js', 'js/selftest.js', 'js/instructor.js']
    .map((s) => i.indexOf('src="' + s + '"'));
  assert.ok(iorder.every((x) => x >= 0));
  assert.deepEqual(iorder, [...iorder].sort((a, b) => a - b));
});
