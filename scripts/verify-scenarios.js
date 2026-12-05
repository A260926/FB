#!/usr/bin/env node
'use strict';
/*!
 * verify-scenarios.js — 题目要求的四个关键脚本场景的可执行演示
 *
 *   node scripts/verify-scenarios.js
 *
 * 用虚拟时钟与假 DOM 驱动真实引擎和受试页控制器（与浏览器里同一份代码），
 * 打印每个场景的中文轨迹；任一断言失败则进程退出码为 1。
 * 同时导出 runAll() 供 tests/scenario-script.test.js 调用。
 */
const assert = require('node:assert/strict');
const Engine = require('../js/engine.js');
const Texture = require('../js/texture.js');
const Participant = require('../js/participant.js');

const lines = [];
function log(s) { lines.push(s); }
function section(title) {
  log('');
  log('============================================================');
  log('  ' + title);
  log('============================================================');
}

/* ---- 假 DOM（与 tests/page-attribution.test.js 同构的最小表面） ---- */
function makeCtx() {
  const puts = [];
  return { puts, createImageData: (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) }), putImageData: (img) => puts.push(img) };
}
function makeEl() {
  return { textContent: '', innerHTML: '', value: '', disabled: false, style: {}, dataset: {},
    classList: { toggle() {}, add() {}, remove() {} }, setAttribute() {}, addEventListener() {}, click() {} };
}
function makeEls() {
  const els = {};
  ['canvasL', 'canvasR'].forEach((id) => { els[id] = { width: 0, height: 0, getContext: () => makeCtx() }; });
  ['patchL', 'patchR', 'trialCounter', 'stairBadge', 'phaseHint', 'windowWrap', 'windowBarFill',
    'windowTime', 'feedback', 'startOverlay', 'pauseOverlay', 'finishOverlay', 'pauseTitle',
    'pauseText', 'finishSummary', 'btnPause', 'seedBadge', 'feed', 'stairCardA', 'stairCardB']
    .forEach((id) => { els[id] = makeEl(); });
  return els;
}
function keyEvent(key, timeStamp, extra) {
  return Object.assign({ key, timeStamp, repeat: false, target: null, preventDefault() {} }, extra || {});
}

/* ================= 场景 1：边界截断 + 反转计数 + 步长减半 ================= */
function scenarioBoundary() {
  section('场景 1 · 边界截断：被截住且数值未变 ≠ 反转；4 次真实反转后减半');
  // 初值正好压在下界 0.10：第一次“连对降步”越过下界但拉回后数值不变
  const s = new Engine.Staircase('A', { minDelta: 0.10, maxDelta: 0.90, step: 0.10, halveAfterReversals: 4 }, 0.10);
  const trace = [];
  const pairDown = (tag) => {
    s.answer('correct');
    const c = s.answer('correct').change;
    trace.push(`[${tag}] 连对2次 → 目标 ${Engine.fmtNum(c.requested)}，落值 ${Engine.fmtNum(c.after)}` +
      (c.clamped ? `（${c.bound === 'min' ? '下界' : '上界'}截断；actualDir=${c.actualDir || 'null'}；反转=${s.reversals}）`
        : `（方向 ${c.actualDir}；反转=${s.reversals}${c.reversal ? '，本次+1' : ''}）`));
    return c;
  };
  trace.push(`初始 level=${s.level} step=${s.step} min=${s.min} max=${s.max}`);
  pairDown('T1');                                   // 0.10 再降：目标 0.00 → 截 0.10，数值未变
  assert.equal(s.level, 0.10); assert.equal(s.reversals, 0);
  let c = s.answer('wrong').change;                  // 0.10→0.20 up（首次真实移动，无反转）
  trace.push(`[错1次] → ${Engine.fmtNum(c.after)} actualDir=${c.actualDir} reversals=${s.reversals}`);
  assert.equal(s.reversals, 0);
  pairDown('T3');                                   // 0.20→0.10 down，与 up 相反 → 反转 1
  assert.equal(s.reversals, 1);
  pairDown('T5');                                   // 0.10 目标 0.00 截断且未变 → 不反转
  assert.equal(s.reversals, 1);
  c = s.answer('wrong').change;                     // 0.10→0.20 up → 反转 2
  assert.equal(s.reversals, 2);
  pairDown('T7');                                   // 0.20→0.10 down → 反转 3
  c = s.answer('wrong').change;                     // 0.10→0.20 up → 反转 4 → 步长减半 0.10→0.05
  assert.equal(s.reversals, 4); assert.equal(s.step, 0.05);
  trace.push(`[第4次反转] 原因：${c.reason}`);
  pairDown('T9');                                   // 新步长 0.05：0.20 → 0.15
  assert.equal(s.level, 0.15);
  trace.forEach((t) => log('  ' + t));
  log(`  结果：level=${Engine.fmtNum(s.level)} step=${Engine.fmtNum(s.step)} reversals=${s.reversals}`);
  return { ok: true, detail: `reversals=${s.reversals}, step=${s.step}, level=${s.level}` };
}

/* ================= 场景 2：捕获试次不更新阶梯 ================= */
function scenarioCatch() {
  section('场景 2 · 捕获试次：照常呈现/记录/作答，两条阶梯状态冻结');
  const s = new Engine.Session({ seed: 'SCENARIO-CATCH', totalTrials: 6, catchEvery: 2, responseWindowMs: 5000, gapMs: 100 });
  s.start(0, { frame: 1 });
  const t1 = s.current;
  s.handleInput({ choice: t1.sideBright, eventTime: 100 });
  log(`  T0001 阶梯A 正式试次：选择${Engine.CHOICE_ZH[t1.sideBright]}（亮侧）→ 正确，A 连对 1/2`);
  s.tick(200, { frame: 2 });
  const tc = s.current;
  log(`  T0002 阶梯${tc.staircaseId}：kind=${tc.kind}，d=${tc.delta}（捕获高差异），` +
    `呈现帧 #${tc.presentations[0].frame}，窗口 ${tc.windows[0].openedAt}–${tc.windows[0].endAt}ms`);
  const before = JSON.stringify(s.stairSnapshot());
  const wrong = tc.sideBright === 'L' ? 'R' : 'L';
  const r = s.handleInput({ choice: wrong, eventTime: 300 });
  const after = JSON.stringify(s.stairSnapshot());
  log(`  捕获试次故意选择${Engine.CHOICE_ZH[wrong]} → 错误（accepted=${r.accepted}, correct=${r.correct}）`);
  log(`  原因：${tc.resolution.reason}`);
  assert.equal(tc.kind, 'catch');
  assert.equal(before, after, '捕获前后阶梯快照必须一致');
  assert.equal(tc.resolution.staircaseUpdated, false);
  assert.ok(s.log.some((e) => e.kind === 'catch_skip'));
  log('  ✅ 断言通过：A/B 快照逐字段不变，捕获记录仍含帧/窗口/阶梯');
  return { ok: true, detail: 'catch T0002 answered wrong; stairs frozen' };
}

/* ================= 场景 3：迟到按键（走页面控制器真实 keyHandler） ================= */
function scenarioLateKeys() {
  section('场景 3 · 迟到按键与页面事件归属（假 DOM + 真实 ParticipantController.keyHandler）');
  const session = new Engine.Session({
    seed: 'SCENARIO-LATE', totalTrials: 4, responseWindowMs: 2000, gapMs: 800, catchEvery: 0, textureSize: 64
  });
  const els = makeEls();
  const ctrl = Participant.createParticipantController({ session, els, env: { storage: null } });
  session.start(0, { frame: 1 });
  ctrl.sync(0);
  log('  T0001（阶梯A）窗口 [0,2000]ms 已呈现，Canvas 已绘制左右纹理');

  const r1 = ctrl.keyHandler(keyEvent('ArrowLeft', 2000));
  log(`  页面收到 keydown(ArrowLeft, timeStamp=2000) → accepted=${r1.accepted} code=${r1.code}`);
  log(`    引擎先泵送时钟：T0001 到期 → status=${session.current.status}；事件归属判定为上一试次迟到`);
  assert.equal(r1.code, 'late_for_previous_trial');
  assert.equal(session.current.status, 'timeout');

  session.tick(2800, { frame: 2 });
  const t2 = session.current;
  log(`  帧泵推进到 2800ms → T0002（阶梯B）呈现，新窗口 [${t2.windows[0].openedAt},${t2.windows[0].endAt}]ms`);

  const r2 = ctrl.keyHandler(keyEvent('ArrowRight', 2050));
  log(`  又一个携带旧时间戳 2050 的按键到达（模拟上一试次迟到事件）→ accepted=${r2.accepted} code=${r2.code}`);
  assert.equal(r2.code, 'event_before_window');
  assert.equal(t2.response, null);
  log('    ✅ 旧事件早于新窗口开启，被拒绝，T0002 未被回答');

  const repeat = ctrl.keyHandler(keyEvent('ArrowLeft', 3000, { repeat: true }));
  log(`  长按自动重复事件 repeat=true → 处理器直接忽略（返回 ${repeat}）`);

  const key = t2.sideBright === 'L' ? 'ArrowLeft' : 'ArrowRight';
  const r3 = ctrl.keyHandler(keyEvent(key, 3000));
  log(`  新窗口内 keydown(${key}, timeStamp=3000) → accepted=${r3.accepted}，归属 ${r3.trialId}，correct=${r3.correct}`);
  assert.equal(r3.accepted, true);
  assert.equal(r3.trialId, 'T0002');

  log('  被拒绝输入台账：');
  session.inputTrace.filter((t) => t.result && t.result.startsWith('rejected')).forEach((t) => {
    log(`    - ${t.result} | choice=${t.choice} | eventTime=${t.eventTime} | ${t.attribution.message}`);
  });
  return { ok: true, detail: 'late/stale/repeat rejected; T0002 answered by in-window key' };
}

/* ================= 场景 4：两条阶梯独立状态 ================= */
function scenarioDualStairs() {
  section('场景 4 · 两条交错阶梯的独立状态（A 全部答对下降 / B 全部答错上升）');
  const s = new Engine.Session({
    seed: 'SCENARIO-DUAL', totalTrials: 8, catchEvery: 0,
    startA: 0.60, startB: 0.12, step: 0.06, minDelta: 0.03, maxDelta: 0.90
  });
  let clock = 0;
  s.start(clock, { frame: 1 });
  let guard = 0;
  while (s.phase !== Engine.PHASE.FINISHED && guard++ < 100) {
    if (s.phase === Engine.PHASE.RESPONDING) {
      const t = s.current;
      clock = Math.max(clock, s.activeWindow().openedAt + 50);
      const choice = t.staircaseId === 'A' ? t.sideBright : (t.sideBright === 'L' ? 'R' : 'L');
      const r = s.handleInput({ choice, eventTime: clock, source: 'scenario' });
      const st = s.staircases[t.staircaseId].snapshot();
      log(`  ${t.id} 槽位=${t.staircaseId} 选择${Engine.CHOICE_ZH[choice]} 结果=${r.correct ? '对' : '错'} → ` +
        `阶梯${t.staircaseId} d=${Engine.fmtNum(st.level)} step=${Engine.fmtNum(st.step)} ` +
        `反转=${st.reversals} 连对=${st.correctStreak}`);
      clock += s.config.gapMs + 10;
      s.tick(clock, { frame: guard + 1 });
    } else if (s.phase === Engine.PHASE.GAP) { clock += 1; s.tick(clock, { frame: guard + 1 }); }
  }
  const A = s.staircases.A.snapshot(), B = s.staircases.B.snapshot();
  const AH = s.staircases.A.history, BH = s.staircases.B.history;
  log(`  终态：A d=${A.level}（期望 0.48）history=${AH.length}；B d=${B.level}（期望 0.36）history=${BH.length}`);
  assert.equal(A.level, 0.48);
  assert.equal(AH.length, 2);
  assert.equal(B.level, 0.36);
  assert.equal(BH.length, 4);
  // 纹理可复现抽查
  const t0 = s.trials[0];
  const pairA = Texture.renderPair(t0);
  const pairB = Texture.renderPair(t0);
  assert.deepEqual(Array.from(pairA.left.data), Array.from(pairB.left.data));
  log('  ✅ 断言通过：A/B 水平、计数、历史互不干扰；同试次纹理重渲染像素一致');
  return { ok: true, detail: `A=${A.level} B=${B.level} independent` };
}

/* ================= 场景 5：暂停恢复重新呈现 ================= */
function scenarioPauseResume() {
  section('场景 5 · 暂停后恢复：重新呈现未完成刺激 + 全新回答窗口');
  const s = new Engine.Session({ seed: 'SCENARIO-PAUSE', totalTrials: 2, responseWindowMs: 4000, gapMs: 300 });
  s.start(0, { frame: 1 });
  const t = s.current;
  const seed = t.texture.seed;
  log(`  ${t.id} 初次呈现：frame=#${t.presentations[0].frame}，窗口#1 [0,4000]，纹理种子=${seed}`);
  s.pause(1000);
  log('  t=1000ms 暂停：窗口计时冻结，期间按键被拒（code=paused）');
  const pausedInput = s.handleInput({ choice: t.sideBright, eventTime: 1100 });
  assert.equal(pausedInput.code, 'paused');
  s.resume(9000, { frame: 88 });
  log(`  t=9000ms 恢复：重新呈现同一种子刺激（frame=#88），旧窗口#1 → superseded`);
  log(`  新窗口#2 [${t.windows[1].openedAt},${t.windows[1].endAt}] 完整 ${t.windows[1].durationMs}ms`);
  assert.equal(t.presentations.length, 2);
  assert.equal(t.windows[1].endAt, 13000);
  assert.equal(t.texture.seed, seed);
  const stale = s.handleInput({ choice: t.sideBright, eventTime: 2000 });
  assert.equal(stale.code, 'event_before_window');
  log('  旧时刻事件 t=2000 按新窗口判定为 event_before_window → 拒绝');
  const ok = s.handleInput({ choice: t.sideBright, eventTime: 9500 });
  assert.equal(ok.accepted, true);
  log(`  新窗口内 t=9500 作答 → 采纳，归属窗口 ${t.response.windowToken}`);
  return { ok: true, detail: 're-presented with fresh window [9000,13000]' };
}

function runAll() {
  const scenarios = [scenarioBoundary, scenarioCatch, scenarioLateKeys, scenarioDualStairs, scenarioPauseResume];
  const results = [];
  for (const fn of scenarios) {
    try { results.push({ name: fn.name || fn.toString().slice(0, 40), ...fn() }); }
    catch (e) {
      section('场景失败：' + fn.name);
      log('  ✗ ' + (e && e.stack ? e.stack : String(e)));
      results.push({ ok: false, error: String(e && e.message || e) });
    }
  }
  return { lines, results };
}

if (require.main === module) {
  const { lines: out, results } = runAll();
  process.stdout.write(out.join('\n') + '\n');
  const failed = results.filter((r) => !r.ok).length;
  console.log('\n============================================================');
  console.log(`  场景脚本结果：${results.length - failed}/${results.length} 通过` + (failed ? `，失败 ${failed}` : ' —— 全部断言通过 ✅'));
  console.log('============================================================\n');
  process.exit(failed ? 1 : 0);
}

module.exports = { runAll };
