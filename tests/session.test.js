'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');

const Engine = require('../js/engine.js');
const { Session, PHASE } = Engine;

const FAST = { seed: 'session-test', totalTrials: 8, responseWindowMs: 4000, gapMs: 100, catchEvery: 0 };

/** 用虚拟时钟跑完整会话；script(trial, clock) 返回选择，默认全对。 */
function runVirtual(session, script) {
  let clock = 0;
  session.start(clock, { frame: 1 });
  let guard = 0;
  while (session.phase !== PHASE.FINISHED && guard++ < 500) {
    if (session.phase === PHASE.RESPONDING) {
      const t = session.current;
      const w = session.activeWindow();
      clock = Math.max(clock, w.openedAt + 50);
      const choice = script ? script(t, clock) : t.sideBright;
      session.handleInput({ choice, eventTime: clock, source: 'test' });
      clock += session.config.gapMs + 10;
      session.tick(clock, { frame: guard + 1 });
    } else if (session.phase === PHASE.GAP) {
      clock += 1;
      session.tick(clock, { frame: guard + 1 });
    } else {
      throw new Error('意外阶段: ' + session.phase);
    }
  }
  return clock;
}

function rejectCodes(session) {
  return session.inputTrace
    .filter((t) => t.result && String(t.result).startsWith('rejected'))
    .map((t) => t.result.replace('rejected:', ''));
}

/* ---------------- 试次三要素独立记录 ---------------- */

test('每个试次独立记录 呈现帧 / 回答窗口 / 所属阶梯', () => {
  const s = new Session({ seed: 'records', totalTrials: 4, responseWindowMs: 3000, gapMs: 50 });
  s.start(0, { frame: 12 });
  const t1 = s.current;

  assert.equal(t1.id, 'T0001');
  assert.equal(t1.staircaseId, 'A');
  assert.equal(t1.assignedBy, 'alternating-A-B');
  assert.equal(t1.presentations.length, 1);
  assert.equal(t1.presentations[0].frame, 12, '呈现帧独立记录');
  assert.equal(t1.presentations[0].at, 0);
  assert.equal(t1.windows.length, 1);
  assert.equal(t1.windows[0].durationMs, 3000);
  assert.equal(t1.windows[0].openedAt, 0);
  assert.equal(t1.windows[0].endAt, 3000);
  assert.match(t1.windows[0].token, /^T0001#W1$/);
  // 三类记录是不同对象、不同字段
  assert.notEqual(t1.presentations[0], t1.windows[0]);
  assert.ok('staircaseId' in t1 && 'frame' in t1.presentations[0] && 'endAt' in t1.windows[0]);

  s.handleInput({ choice: t1.sideBright, eventTime: 100 });
  s.tick(160, { frame: 13 }); // gap 100 → T2 在 160 呈现
  const t2 = s.current;
  assert.equal(t2.id, 'T0002');
  assert.equal(t2.staircaseId, 'B', '严格交错：第 2 试次归 B');
  assert.equal(t2.presentations[0].frame, 13);
  assert.equal(t2.windows[0].openedAt, 160);
  assert.equal(t2.windows[0].endAt, 3160);
});

test('A/B 严格交替覆盖全部试次', () => {
  const s = new Session({ seed: 'alt', totalTrials: 10, responseWindowMs: 60000, gapMs: 1 });
  runVirtual(s);
  assert.deepEqual(s.trials.map((t) => t.staircaseId),
    ['A', 'B', 'A', 'B', 'A', 'B', 'A', 'B', 'A', 'B']);
});

/* ---------------- 捕获试次 ---------------- */

test('捕获试次照常记录作答与三要素，但两条阶梯状态完全不变', () => {
  const s = new Session({ seed: 'catch', totalTrials: 6, catchEvery: 2, responseWindowMs: 5000, gapMs: 100 });
  s.start(0, { frame: 1 });
  const t1 = s.current; // T1 A 正式
  s.handleInput({ choice: t1.sideBright, eventTime: 100 }); // A 连对 1
  s.tick(200, { frame: 2 }); // T2 B 捕获
  const tc = s.current;
  assert.equal(tc.kind, 'catch');
  assert.equal(tc.staircaseId, 'B', '捕获仍占用 B 的交错槽位并记录所属阶梯');
  assert.ok(tc.presentations[0].frame != null && tc.windows[0].endAt > 0);
  assert.equal(tc.delta, s.config.catchDelta);

  const before = JSON.stringify(s.stairSnapshot());
  // 捕获试次故意答错
  const wrongChoice = tc.sideBright === 'L' ? 'R' : 'L';
  const res = s.handleInput({ choice: wrongChoice, eventTime: 300 });
  assert.equal(res.accepted, true);
  assert.equal(res.correct, false);
  assert.equal(tc.resolution.outcome, 'wrong');
  assert.equal(tc.resolution.catch, true);
  assert.equal(tc.resolution.staircaseUpdated, false);
  assert.equal(JSON.stringify(s.stairSnapshot()), before, '捕获不更新任何阶梯（含 streak/reversals）');
  assert.ok(s.log.some((e) => e.kind === 'catch_skip' && /不更新阶梯/.test(e.title + e.detail)));

  // 捕获的作答仍计入试次记录
  assert.equal(tc.response.choice, wrongChoice);
  assert.equal(tc.status, 'answered_wrong');
});

test('markNextCatch 可把下一试次手动设为捕获，且不影响后续节奏', () => {
  const s = new Session({ seed: 'manual-catch', totalTrials: 4, catchEvery: 0, gapMs: 100 });
  s.start(0, { frame: 1 }); // T1 A [0,4000]
  s.handleInput({ choice: s.current.sideBright, eventTime: 10 }); // T1 作答 → gapEnds=110
  s.tick(110, { frame: 2 }); // → T2 B 在 110 呈现
  assert.equal(s.current.id, 'T0002');
  s.markNextCatch(); // 标记作用于下一次 beginTrial（T3）
  s.handleInput({ choice: s.current.sideBright, eventTime: 120 }); // 正常作答 T2 → gapEnds=220
  s.tick(220, { frame: 3 }); // → T3
  assert.equal(s.current.id, 'T0003');
  assert.equal(s.current.kind, 'catch', '手动标记在下一试次生效');
  assert.equal(s.current.staircaseId, 'A', '捕获仍走交替槽位');
  // 标记只消费一次：T4 恢复正式
  s.handleInput({ choice: s.current.sideBright, eventTime: 230 });
  s.tick(330, { frame: 4 });
  assert.equal(s.current.id, 'T0004');
  assert.equal(s.current.kind, 'normal');
  assert.equal(s.current.staircaseId, 'B');
});

/* ---------------- 超时 ---------------- */

test('超时是独立结局：不伪装答错、不移动阶梯、窗口记录为 timeout', () => {
  const s = new Session({ seed: 'timeout', totalTrials: 3, responseWindowMs: 1000, gapMs: 100 });
  s.start(0, { frame: 1 });
  const t = s.current;
  const stairBefore = JSON.stringify(s.staircases[t.staircaseId].snapshot());

  s.tick(999, { frame: 2 });
  assert.equal(s.phase, PHASE.RESPONDING, '未到截止仍在作答');
  s.tick(1000, { frame: 3 });
  assert.equal(t.status, 'timeout');
  assert.equal(t.response, null, '超时不得构造 response（尤其不能是 correct:false）');
  assert.equal(t.resolution.outcome, 'timeout');
  assert.equal(t.resolution.staircaseUpdated, false);
  assert.equal(t.windows[0].closeReason, 'timeout');
  assert.equal(t.windows[0].closedAt, 1000);
  assert.equal(JSON.stringify(s.staircases[t.staircaseId].snapshot()), stairBefore, '阶梯状态逐字段不变');
  assert.ok(s.log.some((e) => e.kind === 'timeout' && /不计为答错|不是答错/.test(e.detail + e.title)));

  // 超时后的迟到按键被拒绝，且不会补记为答错
  const late = s.handleInput({ choice: 'L', eventTime: 1050 });
  assert.equal(late.accepted, false);
  assert.equal(late.code, 'late_for_previous_trial');
  assert.equal(t.status, 'timeout');
  assert.equal(t.response, null);
});

/* ---------------- 迟到按键与事件归属 ---------------- */

test('上一试次的迟到按键：间隙中拒绝，新窗口中的旧时间戳事件也拒绝', () => {
  const s = new Session({ seed: 'late-key', totalTrials: 4, responseWindowMs: 2000, gapMs: 800 });
  s.start(0, { frame: 1 }); // T1 窗口 [0,2000]
  const t1 = s.current;

  // 事件在截止后 50ms 才到达页面（模拟迟到按键）
  const late1 = s.handleInput({ choice: 'L', eventTime: 2050, source: 'key', key: 'ArrowLeft', frame: 60 });
  assert.equal(late1.accepted, false);
  assert.equal(late1.code, 'late_for_previous_trial');
  assert.equal(t1.status, 'timeout');
  assert.equal(t1.response, null);
  assert.ok(s.inputTrace[s.inputTrace.length - 1].attribution.message.includes('T0001'));

  // 间隙结束 → T2 新窗口 [2850? 见下]
  // 注意迟到事件时刻 2050 落账超时，gapEndsAt = 2050 + 800 = 2850
  s.tick(2850, { frame: 61 });
  const t2 = s.current;
  assert.equal(t2.id, 'T0002');
  assert.equal(t2.staircaseId, 'B');
  assert.equal(t2.windows[0].openedAt, 2850);
  assert.equal(t2.windows[0].endAt, 4850);

  // 一个携带旧事件时间戳的输入在 T2 窗口期间才被处理（队列/归属错乱的防御场景）
  const stale = s.handleInput({ choice: 'R', eventTime: 2050, source: 'key', key: 'ArrowRight' });
  assert.equal(stale.accepted, false);
  assert.equal(stale.code, 'event_before_window');
  assert.equal(t2.response, null, '旧事件绝不能回答新试次');

  // 新窗口内的真实按键正常归属 T2
  const ok = s.handleInput({ choice: t2.sideBright, eventTime: 3000, source: 'key', key: 'ArrowRight' });
  assert.equal(ok.accepted, true);
  assert.equal(ok.trialId, 'T0002');
  assert.equal(t2.response.windowToken, 'T0002#W1');
  assert.equal(t2.response.at, 3000);

  const codes = rejectCodes(s);
  assert.deepEqual(codes, ['late_for_previous_trial', 'event_before_window']);
});

test('窗口时间归属：开启前事件拒绝；截止后入口事件先落超时再按迟到拒绝', () => {
  const s = new Session({ seed: 'edge-time', totalTrials: 2, responseWindowMs: 1000, gapMs: 50 });
  s.start(10000, { frame: 1 }); // 非零基准时钟：窗口 [10000,11000]
  const t = s.current;
  assert.equal(t.windows[0].openedAt, 10000);
  assert.equal(t.windows[0].endAt, 11000);

  // 直接验证归属判定的两个边界码（不驱动状态变更）
  assert.equal(s._attribute(9999).code, 'event_before_window');
  assert.equal(s._attribute(11001).code, 'event_after_window_deadline');

  // 走页面入口：handleInput 会先用事件时刻泵送时钟
  const before = s.handleInput({ choice: 'L', eventTime: 9999 });
  assert.equal(before.code, 'event_before_window');
  assert.equal(t.response, null);

  const after = s.handleInput({ choice: 'L', eventTime: 11001 });
  assert.equal(after.accepted, false);
  assert.equal(after.code, 'late_for_previous_trial', '截止时刻泵送已使 T1 落超时，该事件归为上一试次迟到');
  assert.equal(t.status, 'timeout');
  assert.equal(t.response, null, '迟到事件不得补成错误回答');
});

test('暂停期间输入一律拒绝', () => {
  const s = new Session({ seed: 'pause-input', totalTrials: 2, responseWindowMs: 4000, gapMs: 200 });
  s.start(0, { frame: 1 });
  s.pause(500);
  const r = s.handleInput({ choice: s.current.sideBright, eventTime: 600 });
  assert.equal(r.accepted, false);
  assert.equal(r.code, 'paused');
  assert.equal(s.current.response, null);
});

/* ---------------- 暂停 / 恢复重新呈现 ---------------- */

test('暂停恢复：同一刺激重新呈现、旧窗口作废、新窗口完整计时', () => {
  const s = new Session({ seed: 'pause-resume', totalTrials: 3, responseWindowMs: 4000, gapMs: 300 });
  s.start(0, { frame: 1 });
  const t = s.current;
  const seed = t.texture.seed;
  const oldEnd = t.windows[0].endAt;

  s.pause(1000);
  assert.equal(s.phase, PHASE.PAUSED);

  // 模拟暂停了很久（虚拟时间跳到 9000）
  s.resume(9000, { frame: 88 });
  assert.equal(s.phase, PHASE.RESPONDING);
  assert.equal(t.presentations.length, 2);
  assert.equal(t.windows.length, 2);

  const [p1, p2] = t.presentations;
  assert.equal(p1.reason, 'initial');
  assert.equal(p2.reason, 'pause_resume');
  assert.equal(p2.frame, 88, '重新呈现的帧号独立记录');
  assert.equal(t.windows[0].status, 'superseded');
  assert.equal(t.windows[0].closeReason, 'pause_resume_represent');
  assert.equal(t.windows[1].openedAt, 9000);
  assert.equal(t.windows[1].endAt, 13000, '新窗口是完整 4000ms，而不是沿用旧截止 ' + oldEnd);
  assert.equal(t.texture.seed, seed, '刺激种子不变 → 同一块纹理重新呈现');

  // 旧时间戳事件（按旧窗口本该有效）在新窗口下被拒
  const oldTimed = s.handleInput({ choice: t.sideBright, eventTime: 2000 });
  assert.equal(oldTimed.accepted, false);
  assert.equal(oldTimed.code, 'event_before_window');

  // 新窗口内作答被采纳
  const ok = s.handleInput({ choice: t.sideBright, eventTime: 9500 });
  assert.equal(ok.accepted, true);
  assert.equal(t.response.windowToken, 'T0001#W2');
});

test('暂停发生在间隙时，恢复后重新开始间隙计时并进入下一试次', () => {
  const s = new Session({ seed: 'pause-gap', totalTrials: 3, responseWindowMs: 1000, gapMs: 500 });
  s.start(0, { frame: 1 });
  s.handleInput({ choice: s.current.sideBright, eventTime: 100 }); // gapEnds 600
  assert.equal(s.phase, PHASE.GAP);
  s.pause(300);
  s.resume(5000, { frame: 9 });
  assert.equal(s.phase, PHASE.GAP);
  assert.equal(s.gapEndsAt, 5500);
  s.tick(5499, { frame: 10 });
  assert.equal(s.current.id, 'T0001');
  s.tick(5500, { frame: 11 });
  assert.equal(s.current.id, 'T0002');
});

/* ---------------- 双阶梯独立状态 ---------------- */

test('两条阶梯按各自试次的答案独立演化（A 全对下降、B 全错上升）', () => {
  const s = new Session({
    seed: 'dual-independent', totalTrials: 8, catchEvery: 0,
    startA: 0.60, startB: 0.12, step: 0.06, minDelta: 0.03, maxDelta: 0.90
  });
  runVirtual(s, (t) => (t.staircaseId === 'A' ? t.sideBright : (t.sideBright === 'L' ? 'R' : 'L')));

  const A = s.staircases.A.snapshot();
  const B = s.staircases.B.snapshot();
  // A 有 4 个试次全对：第 2、4 次连对触发两次下降 0.60→0.54→0.48（每次连对的第一发只计数）
  assert.equal(A.level, 0.48);
  assert.equal(s.staircases.A.history.length, 2);
  assert.equal(A.correctStreak, 0);
  // B 有 4 个试次全错：每次立即上升 0.12→0.18→0.24→0.30→0.36
  assert.equal(B.level, 0.36);
  assert.equal(s.staircases.B.history.length, 4);
  assert.equal(B.correctStreak, 0);
  // 历史记录只挂在各自阶梯上，且 trialId 与槽位一致
  assert.ok(s.staircases.A.history.every((c) => s.trials.find((t) => t.id === c.trialId).staircaseId === 'A'));
  assert.ok(s.staircases.B.history.every((c) => s.trials.find((t) => t.id === c.trialId).staircaseId === 'B'));
});

test('一条阶梯被边界截断/反转不影响另一条的计数与水平', () => {
  const s = new Session({
    seed: 'dual-clamp', totalTrials: 10, catchEvery: 0,
    startA: 0.05, startB: 0.5, step: 0.1, minDelta: 0.05, maxDelta: 0.95,
    responseWindowMs: 60000, gapMs: 1
  });
  s.start(0, { frame: 1 });
  // A 的前两个试次（T1、T3）都答对 → A 从 0.05 试图降到 -0.05 被截
  s.handleInput({ choice: s.current.sideBright, eventTime: 1 });
  s.tick(2, { frame: 2 }); // T2 B
  const bAfterT2 = JSON.stringify(s.staircases.B.snapshot());
  s.handleInput({ choice: s.current.sideBright === 'L' ? 'R' : 'L', eventTime: 3 }); // B 答错 → 0.6
  s.tick(4, { frame: 3 }); // T3 A
  s.handleInput({ choice: s.current.sideBright, eventTime: 5 }); // A 连对第二发 → 截断
  const A = s.staircases.A.snapshot();
  const B = s.staircases.B.snapshot();
  assert.equal(A.level, 0.05);
  assert.equal(A.reversals, 0);
  assert.equal(B.level, 0.6, 'B 只被自己的答错推动 0.5→0.6');
  assert.equal(JSON.parse(bAfterT2).level, 0.5, 'T2 呈现时尚未作答，B 保持初值');
  assert.equal(B.reversals, 0);
});

/* ---------------- 序列化 / 保存继续 ---------------- */

test('会话 JSON 往返保留全部记录与阶梯状态，载入后可继续', () => {
  const s = new Session({ seed: 'save-resume', totalTrials: 6, catchEvery: 2, responseWindowMs: 2000, gapMs: 100 });
  s.start(0, { frame: 1 });
  s.handleInput({ choice: s.current.sideBright, eventTime: 100 }); // T1 已答，进入 gap
  s.tick(210, { frame: 2 }); // T2 呈现（捕获）
  // 在 T2 作答到一半之前保存：直接序列化当前 responding
  const json = JSON.stringify(s.toJSON());
  const loaded = Engine.deserialize(json);
  assert.equal(loaded.phase, PHASE.PAUSED, '进行中会话载入后落到 paused，等待显式继续');
  assert.equal(loaded.pausedFrom, PHASE.RESPONDING);
  assert.equal(loaded.trials.length, 2);
  assert.equal(loaded.current.id, 'T0002');
  assert.deepEqual(loaded.staircases.A.snapshot(), s.staircases.A.snapshot());
  assert.deepEqual(loaded.staircases.B.snapshot(), s.staircases.B.snapshot());
  // 记录里没有像素数组（只有种子参数），文件小且可复现
  assert.ok(!json.includes('Uint8Clamped'));

  loaded.resume(5000, { frame: 77 });
  assert.equal(loaded.current.presentations.length, 2);
  assert.equal(loaded.current.windows[1].endAt, 7000);
  const r = loaded.handleInput({ choice: loaded.current.sideBright, eventTime: 5100 });
  assert.equal(r.accepted, true);
  // 继续推进能产生 T3 且交错回到 A
  loaded.tick(5210, { frame: 78 });
  assert.equal(loaded.current.id, 'T0003');
  assert.equal(loaded.current.staircaseId, 'A');
});

test('已结束会话载入后保持 finished，可查看完整结果', () => {
  const s = new Session({ seed: 'finished-save', totalTrials: 4, catchEvery: 0 });
  runVirtual(s);
  assert.equal(s.phase, PHASE.FINISHED);
  const loaded = Engine.deserialize(JSON.stringify(s.toJSON()));
  assert.equal(loaded.phase, PHASE.FINISHED);
  assert.equal(loaded.trials.length, 4);
  assert.ok(loaded.log.some((e) => e.kind === 'session_finished'));
});

test('非本演示会话文件被拒绝', () => {
  assert.throws(() => Engine.deserialize({ app: 'other', config: {} }), /不是本演示的会话文件/);
  assert.throws(() => Engine.deserialize('{not json'), SyntaxError);
});

/* ---------------- 端到端虚拟课堂 ---------------- */

test('完整 12 试次（含捕获）虚拟运行：日志、记录、结束摘要自洽', () => {
  const s = new Session({ seed: 'e2e-class', totalTrials: 12, catchEvery: 4, responseWindowMs: 3000, gapMs: 80 });
  let catches = 0;
  runVirtual(s, (t) => {
    if (t.kind === 'catch') { catches++; return t.sideBright; } // 捕获也答对
    // 正式试次：80% 答对的确定性策略（按种子无关的固定规则：奇数序号故意错）
    return t.index % 5 === 4 ? (t.sideBright === 'L' ? 'R' : 'L') : t.sideBright;
  });
  assert.equal(s.phase, PHASE.FINISHED);
  assert.equal(s.trials.length, 12);
  assert.equal(catches, 3, '第 4/8/12 试次为捕获');
  assert.ok(s.log.some((e) => e.kind === 'catch_skip'));
  // 每个试次都有帧、窗口、阶梯三要素
  for (const t of s.trials) {
    assert.ok(t.presentations.length >= 1 && t.presentations[0].frame != null);
    assert.ok(t.windows.length >= 1 && t.windows[0].durationMs === 3000);
    assert.ok(['A', 'B'].includes(t.staircaseId));
    assert.ok(['presented', 'answered_correct', 'answered_wrong', 'timeout'].includes(t.status));
  }
  // 没有任何超时（虚拟作答都在窗口内）
  assert.equal(s.trials.some((t) => t.status === 'timeout'), false);
  // 阶梯历史中的每条 change 都有中文原因
  for (const id of ['A', 'B']) {
    for (const c of s.staircases[id].history) assert.ok(c.reason.length > 10);
  }
});
