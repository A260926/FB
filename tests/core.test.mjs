import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  Machine,
  parseProgram,
  exportRecord,
  replayRecord,
  digestTimeline,
  DEFAULT_CONFIG,
} from '../src/core.js';
import { SCENARIOS, SCENARIO_BY_ID } from '../src/scenarios.js';

const FAST = { latencies: { MOVI: 1, ADD: 1, MUL: 1, BRANCH: 1, TRAP: 1 } };

function trace(machine) {
  const out = [];
  let snap;
  while ((snap = machine.step())) out.push(snap);
  return out;
}

function byTag(snapshot, tag) {
  return snapshot.rob.find((entry) => entry.tag === tag) ?? null;
}

function commitOrder(snapshots) {
  return snapshots
    .flatMap((s) => s.commits.map((c) => ({ cycle: s.cycle, tag: c.tagNumber, index: c.index, kind: c.kind })));
}

/* ------------------------------------------------------------------ */
/* 解析                                                                */
/* ------------------------------------------------------------------ */

test('解析：标签、注释、条件、目标序号与错误位置', () => {
  const parsed = parseProgram(`
    // 单行标签
start: MOVI r1, 4
    ADD r2,r1,r1   # 行尾注释
loop: BRANCH true,loop
    BRANCH r2,3
end: TRAP
`);
  assert.equal(parsed.errors.length, 0);
  assert.equal(parsed.instructionCount, 5);
  assert.equal(parsed.labels.get('start'), 0);
  assert.equal(parsed.labels.get('loop'), 2);
  assert.equal(parsed.labels.get('end'), 4);
  assert.equal(parsed.instructions[0].imm, 4);
  assert.equal(parsed.instructions[2].target.index, 2);
  assert.equal(parsed.instructions[3].target.index, 3);

  const bad = parseProgram('MOVI r1,foo\nADD r0,r1\nTRAP 1');
  assert.equal(bad.errors.length, 3);
  assert.deepEqual(bad.errors.map((e) => e.lineNo), [1, 2, 3]);
});

/* ------------------------------------------------------------------ */
/* 每周期标签归属                                                      */
/* ------------------------------------------------------------------ */

test('标签归属：发射分配唯一标签，重命名表映射到该标签，消费者记录生产者标签', () => {
  const m = new Machine('MOVI r1,10\nMUL r2,r1,r1\nADD r3,r2,r7', {
    ...FAST,
    latencies: { MOVI: 3, MUL: 2, ADD: 2, BRANCH: 1, TRAP: 1 },
  });
  const s1 = m.step();
  assert.deepEqual(s1.issue.map((i) => i.tag), ['#0', '#1']);
  assert.deepEqual(s1.issue.map((i) => i.index), [0, 1], '第 0、1 条指令先发射');
  assert.equal(s1.rename.r1, '#0', '发射 MOVI 后 r1 指向 #0');
  assert.equal(s1.rename.r2, '#1', '发射 MUL 后 r2 指向 #1');
  assert.equal(s1.issue[0].sources.length, 0, 'MOVI 无源操作数');
  assert.equal(s1.issue[1].sources[0].tag, '#0', 'MUL 的源操作数记录生产者标签 #0');
  assert.equal(s1.issue[1].sources[0].ready, false);
  assert.equal(s1.issue[1].sources[0].display, '#0(等待)');

  const s2 = m.step();
  assert.deepEqual(s2.issue.map((i) => i.tag), [], '两个保留站仍被 #0/#1 占用');
  assert.equal(s2.rename.r3, 'r3@3', 'ADD 尚未发射，r3 仍指向架构值');
  let s4 = null;
  let snap = s2;
  while (!s4 && (snap = m.step())) s4 = snap.issue.length ? snap : null;
  assert.ok(s4, '保留站释放后 ADD 才能发射');
  const issue3 = s4.issue.find((i) => i.index === 2);
  assert.ok(issue3, '发射的是第 2 条 ADD');
  assert.equal(issue3.tag, '#2', '标签在发射时分配，编号单调递增');
  assert.equal(s4.rename.r3, '#2');
  assert.equal(issue3.sources[0].tag, '#1', 'ADD 等待 MUL 的标签 #1');
  assert.deepEqual(s4.rob.map((r) => r.tag), ['#0', '#1', '#2'], 'ROB 标签单调递增且与发射一致');
});

test('标签归属：完成写回只唤醒标签相同消费者；结果进 ROB 但映射/架构值不变', () => {
  const m = new Machine('MOVI r1,10\nMUL r2,r1,r1', {
    latencies: { MOVI: 2, MUL: 2, ADD: 2, BRANCH: 1, TRAP: 1 },
  });
  const s1 = m.step();
  const completionSnap = [s1, m.step(), m.step()].find((s) => s.completions.some((c) => c.tag === '#0'));
  assert.ok(completionSnap, 'MOVI #0 在后续周期执行完成');
  const c = completionSnap.completions.find((x) => x.tag === '#0');
  assert.deepEqual(
    [...new Set(c.woken.map((w) => w.consumer))],
    ['#1'],
    '只有消费者 #1 被唤醒（两个源操作数各一条唤醒记录）',
  );
  assert.deepEqual(c.woken.map((w) => w.operand).sort(), ['srcA', 'srcB']);
  assert.equal(c.value, 10);
  assert.equal(completionSnap.rename.r1, '#0', '写回不改变映射');
  assert.equal(completionSnap.arch.r1, 1, '写回不改变架构值');
  assert.equal(byTag(completionSnap, '#1').sources[0].ready, true);
});

/* ------------------------------------------------------------------ */
/* 顺序提交                                                            */
/* ------------------------------------------------------------------ */

test('顺序提交：后完成的指令不能越过未完成队首；架构值只在提交时更新', () => {
  const m = new Machine('MOVI r1,5\nMUL r1,r7,r1\nADD r2,r1,r7', {
    latencies: { MOVI: 1, MUL: 8, ADD: 2, BRANCH: 1, TRAP: 1 },
  });
  const snaps = trace(m);
  // 找到 #1 已完成但 #0 尚未结束的周期，确认没有越过队首的提交。
  const early = snaps.find((s) => byTag(s, '#1')?.state === 'done' && s.commits.length === 0);
  assert.ok(early, '存在 #1 已完成而队首 #0 尚未提交的周期');
  const order = commitOrder(snaps);
  assert.deepEqual(order.map((c) => c.tag), [0, 1, 2], '提交标签严格递增');
  assert.deepEqual(order.map((c) => c.index), [0, 1, 2], '提交严格按程序顺序');
  assert.equal(m.summary().finalArch.r1, 35);
  assert.equal(m.summary().finalArch.r2, 42);
  // 架构值在 #1 提交周期之前不能变成 35。
  for (const s of snaps) {
    if (!s.committedIndices.includes(1)) {
      assert.notEqual(s.arch.r1, 35, `周期 ${s.cycle}：MUL 未提交时架构值不得为 35`);
    }
  }
});

test('顺序提交：commitWidth=2 时也只在队首连续完成才双提交', () => {
  const m = new Machine('MOVI r1,1\nMOVI r2,2\nMOVI r3,3', {
    ...FAST,
    commitWidth: 2,
    latencies: { MOVI: 1, MUL: 1, ADD: 1, BRANCH: 1, TRAP: 1 },
  });
  const snaps = trace(m);
  const doubles = snaps.filter((s) => s.commits.length > 1);
  assert.ok(doubles.length >= 1);
  for (const s of doubles) {
    const tags = s.commits.map((c) => c.tagNumber);
    assert.deepEqual(tags, tags.slice().sort((a, b) => a - b), '同周期多提交仍按标签顺序');
    for (const pair of tags.slice(1)) assert.ok(tags.includes(pair - 1), '双提交必须连续队首');
  }
});

/* ------------------------------------------------------------------ */
/* WAW / RAW / 标签唤醒                                                  */
/* ------------------------------------------------------------------ */

test('写后写：旧写者只唤醒自己标签的消费者，不覆盖新映射', () => {
  const m = new Machine(SCENARIO_BY_ID['waw-old-writer'].program, SCENARIO_BY_ID['waw-old-writer'].config);
  const snaps = trace(m);
  // 找到 MOVI #0 写回的周期。
  const w0 = snaps.find((s) => s.completions.some((c) => c.tag === '#0'));
  assert.ok(w0);
  const c0 = w0.completions.find((c) => c.tag === '#0');
  assert.deepEqual(c0.woken.map((w) => w.consumer), ['#1'], '旧写者只唤醒等待 #0 的 MUL');
  const add = byTag(w0, '#2');
  assert.equal(add.sources[0].tag, '#1', 'ADD 读取新映射 #1，不等待旧写者 #0');
  // MOVI #0 提交后，架构值与映射应分开：架构暂时为旧值，映射仍指向 #1。
  const afterC0 = snaps.find((s) => s.committedTags.includes('#0'));
  assert.equal(afterC0.arch.r1, 10, '旧写者提交后架构值暂时为旧值');
  assert.equal(afterC0.rename.r1, '#1', '重命名表保留新映射，不被旧提交覆盖');
  assert.ok(afterC0.events.some((e) => e.type === 'rename-preserved'), '记录“保留新映射”事件');
  const summary = m.summary();
  assert.equal(summary.finalArch.r1, 70);
  assert.equal(summary.finalArch.r2, 77);
});

test('写后读：一个写者广播唤醒同标签的多个消费者，不误唤醒不同标签', () => {
  const m = new Machine(SCENARIO_BY_ID['raw-fanout'].program, {
    ...SCENARIO_BY_ID['raw-fanout'].config,
    stationCount: 4,
    latencies: { MOVI: 2, MUL: 8, ADD: 2, BRANCH: 1, TRAP: 1 },
  });
  const snaps = trace(m);
  const w = snaps.find((s) => s.completions.some((c) => c.tag === '#2'));
  assert.ok(w, 'MUL #2 执行完成');
  const c = w.completions.find((x) => x.tag === '#2');
  assert.deepEqual(
    c.woken.map((x) => `${x.consumer}.${x.operand}`).sort(),
    ['#3.srcA', '#4.srcA', '#5.srcA'],
    'MUL 的标签广播唤醒三条等待它的 ADD',
  );
  // 每一条被唤醒的消费者都记录生产者标签 #2（而不是别的标签）。
  assert.ok(c.woken.every((x) => x.tag === '#2'));
  const summary = m.summary();
  assert.equal(summary.finalArch.r3, 12);
  assert.equal(summary.finalArch.r4, 15);
  assert.equal(summary.finalArch.r5, 16);
  assert.equal(summary.finalArch.r6, 12);
});

/* ------------------------------------------------------------------ */
/* 精确异常                                                            */
/* ------------------------------------------------------------------ */

test('精确异常：TRAP 执行完成仅挂起；成为 ROB 队首提交时才报告，位置正确', () => {
  const scenario = SCENARIO_BY_ID['trap-at-head'];
  const m = new Machine(scenario.program, scenario.config);
  const snaps = trace(m);
  const armed = snaps.find((s) => byTag(s, '#3')?.trapArmed);
  assert.ok(armed, 'TRAP #3 先执行完成');
  assert.equal(armed.report.status, 'pending', '执行完成的 TRAP 仍不报告异常');
  assert.equal(armed.report.reported, false);
  assert.equal(armed.traps.find((t) => t.tag === '#3').isHead, false, '此时 TRAP 不在队首');
  assert.equal(armed.rob[0].tag, '#1', '队首仍是更老的 MUL（#0 已提交）');
  const reported = snaps.find((s) => s.report.status === 'reported');
  assert.ok(reported);
  assert.deepEqual(
    { tag: reported.report.label, index: reported.report.index, cycle: reported.report.cycle },
    { tag: '#3', index: 3, cycle: reported.cycle },
    '异常标签/指令序号/报告周期一致',
  );
  assert.equal(reported.commits[0].tag, '#3', '报告发生在该周期 TRAP 自身提交时');
  assert.equal(reported.commits[0].kind, 'trap');
  assert.equal(reported.traps.length, 0, '报告后 ROB 已清空');
  const summary = m.summary();
  assert.equal(summary.trapReported, true);
  assert.deepEqual(summary.committedProgramIndices, [0, 1, 2, 3], 'TRAP 及其之前提交，其后不提交');
  assert.ok(!summary.committedProgramIndices.includes(4), 'TRAP 之后的 MOVI 未提交');
  assert.equal(summary.finalArch.r6, 6, 'TRAP 之后的写不生效');
  assert.equal(summary.trapReport.index, 3, '异常位置为 TRAP 自身的指令序号');
});

test('精确异常：年轻 TRAP 未到队首时更老分支判错 → 异常随错路径丢弃', () => {
  const scenario = SCENARIO_BY_ID['sample-branch-discards-trap'];
  // 放大 MUL 无关；这里刻意让 TRAP 快速完成、分支延迟很长，确保“TRAP 先完成”的时序。
  const m = new Machine(scenario.program, {
    ...scenario.config,
    latencies: { MOVI: 2, BRANCH: 8, TRAP: 1, ADD: 2, MUL: 8 },
  });
  const snaps = trace(m);
  const armed = snaps.find((s) => byTag(s, '#2')?.trapArmed);
  assert.ok(armed, '年轻 TRAP 先执行完成并挂起异常');
  assert.equal(armed.report.status, 'pending', '尚未报告');
  const redirect = snaps.find((s) => s.squashes.some((sq) => sq.redirect));
  assert.ok(redirect);
  const squash = redirect.squashes.find((sq) => sq.redirect);
  assert.deepEqual(squash.victims.map((v) => v.tag), ['#2', '#3'], 'TRAP 与其后指令一起被丢弃');
  assert.equal(squash.victims[0].trapArmed, true, '被丢弃的 TRAP 当时已挂起异常');
  assert.ok(redirect.events.some((e) => e.type === 'trap-discarded' && e.tag === '#2'));
  const summary = m.summary();
  assert.equal(summary.trapReported, false, '错路径上的异常不报告');
  assert.deepEqual(summary.discardedArmedTraps.map((t) => t.tag), ['#2']);
  assert.deepEqual(summary.committedProgramIndices, [0, 1, 3], '分支提交后从目标重新取指并提交');
});

test('异常位置：TRAP 前一条未提交时不会报告；报告周期由队列前序指令决定', () => {
  const m = new Machine('MOVI r3,2\nMUL r4,r3,r3\nTRAP', {
    latencies: { MOVI: 1, MUL: 6, ADD: 1, BRANCH: 1, TRAP: 1 },
  });
  const snaps = trace(m);
  const reportSnap = snaps.find((s) => s.report.status === 'reported');
  const trapCommit = reportSnap.commits.find((c) => c.kind === 'trap');
  assert.equal(trapCommit.index, 2);
  // MUL 的提交必须早于 TRAP 报告。
  const mulCommit = snaps.find((s) => s.commits.some((c) => c.index === 1));
  assert.ok(mulCommit.cycle < reportSnap.cycle);
  assert.equal(reportSnap.report.cycle, reportSnap.cycle);
  // 报告与 TRAP 自身提交同周期。
  assert.equal(reportSnap.report.cycle, trapCommit ? reportSnap.cycle : null);
});

/* ------------------------------------------------------------------ */
/* 分支回退                                                            */
/* ------------------------------------------------------------------ */

test('分支回退：恢复重命名、保留已提交结果、丢弃年轻指令并重取指', () => {
  const scenario = SCENARIO_BY_ID['branch-chooses-target'];
  const m = new Machine(scenario.program, {
    ...scenario.config,
    latencies: { MOVI: 3, BRANCH: 8, TRAP: 1, ADD: 2, MUL: 2 },
  });
  const snaps = trace(m);
  // 让错路径上的 MOVI r3 在分支判定之前写回：r3 的映射被改成年轻标签。
  const beforeRedirect = snaps.find(
    (s) => s.squashes.length === 0 && byTag(s, '#3')?.state === 'done' && byTag(s, '#2')?.state === 'done',
  );
  assert.ok(beforeRedirect, '错路径指令已执行完成');
  assert.equal(beforeRedirect.rename.r3, '#3', '错路径 MOVI 已把 r3 映射改成年轻标签');
  const squashSnap = snaps.find((s) => s.squashes.length > 0);
  const sq = squashSnap.squashes[0];
  assert.ok(sq.redirect);
  assert.equal(sq.redirect.index, 5);
  assert.equal(sq.redirect.label, 'target');
  assert.deepEqual(
    sq.victims.map((v) => `${v.tag}:${v.index}`),
    ['#3:3', '#4:4', '#5:5'],
    '错路径上的 MOVI/TRAP 以及错路径取指到的目标副本都被丢弃',
  );
  assert.ok(sq.victims.every((v) => v.index >= 3), '只丢弃比分支年轻的指令');
  assert.ok(sq.mappingChanges.includes('r3: #3 → r3@3'), 'r3 映射恢复为已提交值');
  // 分支自身与更老指令已提交。
  assert.deepEqual(squashSnap.committedIndices, [0, 1, 2], '更老结果保留');
  assert.equal(squashSnap.commits[0].kind, 'branch-mispredict', '分支在提交时判定错路径');
  // 回退之后重新取指：标签编号只前进不复用，目标处重新发射为 #6。
  const squashIndex = snaps.indexOf(squashSnap);
  const newIssue = snaps.slice(squashIndex + 1).find((s) => s.issue.length);
  assert.ok(newIssue, '回退后重新取指/发射');
  assert.equal(newIssue.issue[0].pc, 'target(#5)', '回退后从目标重新取指');
  assert.equal(newIssue.issue[0].index, 5, '重取的目标指令序号仍是 5');
  assert.equal(newIssue.issue[0].tag, '#6', '被丢弃的标签 #5 不复用，分配新标签');
  assert.ok(!snaps.some((s) => s.committedIndices.includes(3) || s.committedIndices.includes(4)), '错路径指令永不提交');
  assert.equal(m.summary().finalArch.r3, 3, '错路径写入不生效');
  assert.equal(m.summary().finalArch.r4, 7, '正确路径的目标指令生效');
});

test('分支：预测正确（不跳转，目标恰为顺序下一条）不回退', () => {
  const m = new Machine('MOVI r1,0\nBRANCH r1,2\nMOVI r2,9', { ...FAST });
  const snaps = trace(m);
  assert.ok(!snaps.some((s) => s.squashes.length), '不产生回退');
  assert.equal(m.summary().branchMispredicts, 0);
  assert.equal(m.summary().finalArch.r2, 9);
});

/* ------------------------------------------------------------------ */
/* 换段与保存重放                                                      */
/* ------------------------------------------------------------------ */

test('换段：清空全部未提交状态，周期号继续，重命名表回到已提交状态', () => {
  const m = new Machine('MOVI r1,10\nMUL r1,r7,r1\nADD r2,r1,r7', {
    latencies: { MOVI: 2, MUL: 8, ADD: 2, BRANCH: 1, TRAP: 1 },
  });
  for (let i = 0; i < 6; i += 1) m.step();
  const before = { cycle: m.cycle, rob: m.rob.length };
  assert.ok(before.rob > 0, '换段前 ROB 中有未提交项');
  const info = m.replaceProgram('MOVI r3,42\nTRAP', '测试换段', { keepArchitecturalState: false });
  assert.equal(info.discardedRob.length, before.rob);
  assert.equal(m.rob.length, 0);
  assert.equal(m.decoded.length, 0);
  assert.equal(m.stations.filter((s) => s.tag).length, 0);
  assert.equal(m.fault, null);
  assert.equal(m.trapReported, false);
  assert.deepEqual(m.arch, JSON.parse(JSON.stringify(DEFAULT_CONFIG.initialRegisters)), '架构寄存器复位');
  const snapshot = m.lastCycle;
  assert.equal(snapshot.kind, 'replace');
  assert.equal(snapshot.cycle, before.cycle, '换段发生在同一周期号');
  assert.equal(snapshot.pc, '#0', 'PC 回到新程序开头');
  // 继续执行时周期号递增，不回到 1。
  m.step();
  assert.equal(m.cycle, before.cycle + 1);
});

test('换段：保留已提交架构结果，但丢弃投机映射', () => {
  const m = new Machine('MOVI r1,10\nMUL r2,r1,r1', { latencies: { MOVI: 1, MUL: 1, ADD: 1, BRANCH: 1, TRAP: 1 } });
  trace(m);
  assert.equal(m.arch.r1, 10);
  m.replaceProgram('MOVI r3,77', '保留架构结果', { keepArchitecturalState: true });
  assert.equal(m.arch.r1, 10, '已提交结果保留');
  assert.equal(m.lastCycle.rename.r1, 'r1@10');
  assert.equal(m.rob.length, 0);
});

test('保存与重放：逐周期摘要一致；重复重放得到相同结果', () => {
  const m = new Machine(SCENARIO_BY_ID['waw-old-writer'].program, SCENARIO_BY_ID['waw-old-writer'].config);
  m.runToEnd();
  const record = exportRecord(m, { title: 'WAW' });
  const r1 = replayRecord(record);
  assert.equal(r1.ok, true);
  assert.equal(r1.identical, true);
  assert.equal(r1.digest, record.traceDigest);
  assert.equal(r1.machine.timeline.length, record.timeline.length);
  assert.deepEqual(r1.machine.summary().finalArch, m.summary().finalArch);
  const r2 = replayRecord(record);
  assert.equal(r2.identical, true);
});

test('保存与重放：含换段的记录也能在同一周期重放换段并一致', () => {
  const m = new Machine('MOVI r1,10\nMUL r1,r7,r1\nADD r2,r1,r7', {
    latencies: { MOVI: 2, MUL: 8, ADD: 2, BRANCH: 1, TRAP: 1 },
  });
  for (let i = 0; i < 6; i += 1) m.step();
  m.replaceProgram('MOVI r3,42\nTRAP', '课程第二段', { keepArchitecturalState: false });
  m.runToEnd();
  const record = exportRecord(m);
  assert.equal(record.segments.length, 2);
  const replay = replayRecord(record);
  assert.equal(replay.ok, true);
  assert.equal(replay.identical, true, `首个差异：${JSON.stringify(replay.firstDifference)}`);
  assert.equal(replay.cycleDiff, 0);
  assert.equal(replay.machine.summary().trapReported, true);
});

test('重放：记录被篡改时报告不一致并给出首个差异快照', () => {
  const m = new Machine('MOVI r1,5\nADD r2,r1,r1', { ...FAST });
  m.runToEnd();
  const record = exportRecord(m);
  record.timeline[2].arch.r1 = 999;
  const replay = replayRecord(record);
  assert.equal(replay.ok, true);
  assert.equal(replay.identical, false);
  assert.equal(replay.savedDigestValid, false, '保存时间线自身摘要已失效');
  assert.ok(replay.firstDifference);
  assert.equal(replay.firstDifference.index, 2);
});

test('换段后保存重放：换段快照与后续标签编号一致', () => {
  const m = new Machine('MOVI r1,2\nMUL r2,r1,r1', { ...FAST, latencies: { MOVI: 1, MUL: 6, ADD: 1, BRANCH: 1, TRAP: 1 } });
  for (let i = 0; i < 4; i += 1) m.step();
  const info = m.replaceProgram('MOVI r5,1\nTRAP', 'faq', { keepArchitecturalState: true });
  const replaceCycle = m.cycle;
  m.runToEnd();
  const record = exportRecord(m);
  const replay = replayRecord(record);
  assert.equal(replay.identical, true);
  assert.equal(record.segments.length, 2);
  assert.equal(record.segments[1].keepArchitecturalState, true);
  assert.equal(info.keepArchitecturalState, true);
  // 换段后标签编号延续，不回到 0。
  const post = m.timeline.filter((s) => s.kind === 'cycle' && s.cycle > replaceCycle);
  assert.ok(post.some((s) => s.issue.some((i) => Number(i.tag.slice(1)) > 2)), '换段后的标签不复用旧编号');
});

/* ------------------------------------------------------------------ */
/* 教学材料整体                                                        */
/* ------------------------------------------------------------------ */

test('材料：每个场景的期望值与执行内核一致', () => {
  for (const scenario of SCENARIOS) {
    const m = new Machine(scenario.program, scenario.config);
    m.runToEnd();
    const summary = m.summary();
    assert.equal(summary.cycleLimitReached, false, `${scenario.id} 不应超周期上限`);
    const exp = scenario.expectations ?? {};
    if (exp.trapReported !== undefined) {
      assert.equal(summary.trapReported, exp.trapReported, `${scenario.id} trapReported`);
    }
    if (exp.committedProgramIndices) {
      assert.deepEqual(summary.committedProgramIndices, exp.committedProgramIndices, `${scenario.id} 提交顺序`);
    }
    if (exp.finalArch) {
      for (const [reg, value] of Object.entries(exp.finalArch)) {
        assert.equal(summary.finalArch[reg], value, `${scenario.id} ${reg}`);
      }
    }
    if (exp.branchMispredicts !== undefined) {
      assert.equal(summary.branchMispredicts, exp.branchMispredicts, `${scenario.id} 错预测次数`);
    }
    if (exp.maxStationUse !== undefined) {
      assert.equal(summary.maxStationUse, exp.maxStationUse, `${scenario.id} 保留站占用`);
    }
    if (typeof exp.maxRobOccupancy === 'number') {
      assert.equal(summary.maxRobOccupancy, exp.maxRobOccupancy, `${scenario.id} ROB 峰值`);
    }
    if (exp.requireRobFullStall) {
      const kinds = m.timeline.flatMap((s) => s.stalls.map((st) => st.kind));
      assert.ok(kinds.includes('rob-full'), `${scenario.id} 应出现 ROB 满停顿`);
      assert.ok(kinds.includes('stations-full'), `${scenario.id} 应出现保留站满停顿`);
    }
    if (exp.discardedArmedTraps) {
      assert.deepEqual(summary.discardedArmedTraps.map((t) => t.tag), exp.discardedArmedTraps, `${scenario.id} 被丢弃的挂起 TRAP`);
    }
    if (exp.trapIndex !== undefined) {
      assert.equal(summary.trapReport.index, exp.trapIndex, `${scenario.id} 异常位置`);
    }
    // 场景自身也要能保存重放。
    const record = exportRecord(m);
    assert.equal(replayRecord(record).identical, true, `${scenario.id} 重放一致`);
  }
});

test('内核快照可 JSON 序列化（保存功能的前提）', () => {
  const m = new Machine(SCENARIO_BY_ID['sample-branch-discards-trap'].program, SCENARIO_BY_ID['sample-branch-discards-trap'].config);
  m.runToEnd();
  const text = JSON.stringify(m.timeline);
  assert.equal(typeof text, 'string');
  assert.equal(digestTimeline(JSON.parse(text)), digestTimeline(m.timeline));
});
