// test/task.test.mjs — 排练路线核心与服务的固定行为测试（node:test，仅内置模块）。
// 覆盖：嵌套重入、同边界先关后开、略过末房子仍回跳、首次经过不激活 ToCoda/Fine、
// 跳转后 ignore/replay 两种策略（含 Coda 后余程）、目标缺失、交叉/结构范围、
// 路线预算、HTTP 版本保存/恢复（处理器 + 真实临时文件持久化）。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync, rmSync, existsSync, readdirSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { EventEmitter } from 'node:events';
import http from 'node:http';

import { compileRoadmap } from '../src/core.mjs';
import { createRequestHandler, createStore, createServer, REPO_ROOT } from '../server.mjs';

const fixture = JSON.parse(readFileSync(new URL('../fixtures/roadmap.json', import.meta.url), 'utf8'));
const idsOf = (r) => r.occurrences.map((o) => o.measureId);
const codes = (r) => r.errors.map((e) => e.code);

function base4(overrides = {}) {
  return {
    measures: [
      { id: 'm1', label: '1' }, { id: 'm2', label: '2' },
      { id: 'm3', label: '3' }, { id: 'm4', label: '4' },
    ],
    repeats: [],
    segno: {},
    coda: {},
    navigation: {},
    repeatsAfterJump: 'ignore',
    maxOccurrences: 512,
    ...overrides,
  };
}

/* ---------------- 1. 固定样例契约 ---------------- */

test('固定样例：12 次发生、passPath、reason 与事件序列', () => {
  const input = JSON.parse(JSON.stringify(fixture));
  const before = JSON.stringify(input);
  const r = compileRoadmap(input);
  assert.equal(r.status, 'ok');
  assert.equal(r.stoppedBy, 'end');
  assert.deepEqual(idsOf(r), ['m1', 'm2', 'm3', 'm1', 'm2', 'm4', 'm5', 'm6', 'm1', 'm2', 'm5', 'm6']);
  assert.deepEqual(r.occurrences[3].passPath, [{ repeatId: 'R', pass: 2 }]);
  assert.equal(r.occurrences[8].reason, 'ds');
  assert.equal(r.occurrences[10].reason, 'coda');
  assert.equal(new Set(r.occurrences.map((o) => o.id)).size, 12);
  for (const o of r.occurrences) {
    const visit = r.occurrences.filter((x) => x.measureId === o.measureId).indexOf(o) + 1;
    assert.equal(o.id, `${o.measureId}#${o.visit}`);
    assert.ok(o.visit >= 1);
    assert.equal(o.visit, visit);
  }
  assert.deepEqual(r.transitions.map((t) => t.kind),
    ['repeat-enter', 'ending-skip', 'repeat-back', 'ending-skip', 'repeat-exit', 'ds', 'coda']);
  const ds = r.transitions.find((t) => t.kind === 'ds');
  const coda = r.transitions.find((t) => t.kind === 'coda');
  assert.equal(ds.at, 8); assert.equal(ds.from, 5); assert.equal(ds.to, 0); assert.equal(ds.al, 'coda');
  assert.equal(coda.at, 10); assert.equal(coda.from, 1); assert.equal(coda.to, 4);
  assert.equal(r.errors.length, 0);
  // 编译不得修改输入
  assert.equal(JSON.stringify(input), before);
  // 返回形状稳定
  assert.deepEqual(Object.keys(r), ['status', 'occurrences', 'transitions', 'stoppedBy', 'errors']);
});

/* ---------------- 2. 消费者变体：去 m2 导航 + m6 DS al=none ---------------- */

test('DS al=none 变体：ignore 13 次且余程空栈；replay 16 次且正常重入', () => {
  const y = { ...fixture, navigation: { m6: { kind: 'ds', target: 'S', al: 'none' } } };
  const ri = compileRoadmap(y);
  assert.equal(ri.status, 'ok');
  assert.equal(ri.occurrences.length, 13);
  assert.deepEqual(idsOf(ri), ['m1', 'm2', 'm3', 'm1', 'm2', 'm4', 'm5', 'm6', 'm1', 'm2', 'm4', 'm5', 'm6']);
  for (let i = 8; i < 13; i++) assert.deepEqual(ri.occurrences[i].passPath, []);
  const lastSkip = ri.transitions.filter((t) => t.kind === 'ending-skip').at(-1);
  assert.equal(lastSkip.repeatId, 'R');
  assert.equal(lastSkip.pass, 2); // ignore 按 owner.times 最终遍过滤：E1 passes=[1] 故 m3 被略
  assert.equal(lastSkip.measureId, 'm3');

  const rp = compileRoadmap({ ...y, repeatsAfterJump: 'replay' });
  assert.equal(rp.occurrences.length, 16);
  assert.deepEqual(rp.occurrences[8].passPath, [{ repeatId: 'R', pass: 1 }]);
  assert.equal(rp.occurrences[8].reason, 'ds');
  assert.equal(rp.occurrences[11].reason, 'repeat');
  assert.deepEqual(rp.occurrences[11].passPath, [{ repeatId: 'R', pass: 2 }]);
  const enters = rp.transitions.filter((t) => t.kind === 'repeat-enter' && t.repeatId === 'R');
  assert.equal(enters.length, 2); // 初始一次 + DS 清栈后 replay 重入一次
  assert.equal(enters[1].at, 8);
});

/* ---------------- 3. 同边界先关后开 ---------------- */

test('相邻相离反复共享边界：先关闭旧段（确定不回跳）再开启新段', () => {
  const seq = base4({
    repeats: [
      { id: 'A', start: 0, end: 2, times: 2, endings: [] },
      { id: 'B', start: 2, end: 4, times: 2, endings: [] },
    ],
  });
  const r = compileRoadmap(seq);
  assert.equal(r.status, 'ok');
  assert.deepEqual(idsOf(r), ['m1', 'm2', 'm1', 'm2', 'm3', 'm4', 'm3', 'm4']);
  assert.equal(r.occurrences[0].reason, 'start');
  assert.equal(r.occurrences[2].reason, 'repeat'); // A 回跳后的 m1
  assert.equal(r.occurrences[6].reason, 'repeat'); // B 回跳后的 m3
  assert.deepEqual(r.transitions.map((t) => t.kind),
    ['repeat-enter', 'repeat-back', 'repeat-exit', 'repeat-enter', 'repeat-back', 'repeat-exit']);
  assert.deepEqual(r.transitions.map((t) => t.repeatId), ['A', 'A', 'A', 'B', 'B', 'B']);
  assert.deepEqual(r.transitions.map((t) => t.at), [0, 2, 4, 4, 6, 8]);
  const exitA = r.transitions.findIndex((t) => t.kind === 'repeat-exit' && t.repeatId === 'A');
  const enterB = r.transitions.findIndex((t) => t.kind === 'repeat-enter' && t.repeatId === 'B');
  assert.ok(exitA >= 0 && enterB > exitA); // 同边界先关后开
  assert.equal(r.transitions[exitA].at, r.transitions[enterB].at);
  // 第一次到达边界 2 时 A 选择回跳，B 不得提前开启
  assert.equal(r.transitions.some((t) => t.kind === 'repeat-enter' && t.repeatId === 'B' && t.at === 2), false);
});

/* ---------------- 4. 嵌套重入与内段次数归 1 ---------------- */

test('嵌套重入：外段下一遍重新进入时内段 pass 归 1', () => {
  const nested4 = base4({
    repeats: [
      { id: 'O', start: 0, end: 4, times: 2, endings: [] },
      { id: 'I', start: 1, end: 3, times: 2, endings: [] },
    ],
  });
  const r4 = compileRoadmap(nested4);
  assert.deepEqual(idsOf(r4), ['m1', 'm2', 'm3', 'm2', 'm3', 'm4', 'm1', 'm2', 'm3', 'm2', 'm3', 'm4']);

  const big = base4().measures.map((m, i) => ({ id: `m${i + 1}`, label: String(i + 1) }));
  big.push({ id: 'm5', label: '5' }, { id: 'm6', label: '6' });
  const r = compileRoadmap({
    measures: big,
    repeats: [
      { id: 'O', start: 0, end: 6, times: 2, endings: [] },
      { id: 'I', start: 1, end: 4, times: 2, endings: [] },
    ],
  });
  assert.equal(r.status, 'ok');
  assert.deepEqual(idsOf(r), [
    'm1', 'm2', 'm3', 'm4', 'm2', 'm3', 'm4', 'm5', 'm6',
    'm1', 'm2', 'm3', 'm4', 'm2', 'm3', 'm4', 'm5', 'm6',
  ]);
  // 外段第二遍中，内段是全新帧 pass=1，栈外->内为 O:2 > I:1
  const reentered = r.occurrences[10];
  assert.equal(reentered.measureId, 'm2');
  assert.deepEqual(reentered.passPath, [{ repeatId: 'O', pass: 2 }, { repeatId: 'I', pass: 1 }]);
  assert.equal(r.occurrences[4].reason, 'repeat'); // 内段第一次回跳后的 m2
  assert.equal(r.occurrences[9].reason, 'repeat'); // 外段回跳后的 m1
  const entersI = r.transitions.filter((t) => t.kind === 'repeat-enter' && t.repeatId === 'I');
  assert.equal(entersI.length, 2);
  assert.deepEqual(entersI.map((t) => t.pass), [1, 1]);
  assert.equal(entersI[1].at, 10);
  // 内段自己的回跳发生在 O 第一遍与第二遍各一次
  const backsI = r.transitions.filter((t) => t.kind === 'repeat-back' && t.repeatId === 'I');
  assert.equal(backsI.length, 2);
  assert.deepEqual(backsI.map((t) => [t.from, t.to, t.pass]), [[4, 1, 2], [4, 1, 2]]);
});

/* ---------------- 5. 略过末房子仍回跳 ---------------- */

test('末房子在第 1 遍被略过时，段结束边界的回跳仍发生', () => {
  const doc = base4({
    repeats: [{
      id: 'R', start: 0, end: 4, times: 2,
      endings: [{ start: 3, end: 4, passes: [2] }],
    }],
  });
  const r = compileRoadmap(doc);
  assert.equal(r.status, 'ok');
  assert.deepEqual(idsOf(r), ['m1', 'm2', 'm3', 'm1', 'm2', 'm3', 'm4']);
  const skipIdx = r.transitions.findIndex((t) => t.kind === 'ending-skip');
  assert.ok(skipIdx >= 0);
  const skip = r.transitions[skipIdx];
  assert.equal(skip.measureId, 'm4');
  assert.equal(skip.pass, 1);
  assert.deepEqual(skip.passes, [2]);
  const next = r.transitions[skipIdx + 1];
  assert.equal(next.kind, 'repeat-back');
  assert.equal(next.repeatId, 'R');
  assert.equal(next.from, 4);
  assert.equal(next.to, 0);
  const m4 = r.occurrences.at(-1);
  assert.equal(m4.id, 'm4#1');
  assert.deepEqual(m4.passPath, [{ repeatId: 'R', pass: 2 }]);
  assert.equal(r.occurrences[3].reason, 'repeat'); // 回跳后重新进入 m1
});

/* ---------------- 5b. 原因跨被略过房子保留 ---------------- */

test('repeat 原因在回跳目标房子被略过时保留到下一次实际发生', () => {
  // R[0,3) 两遍；房子 [0,1) 只在第 1 遍演奏 => 第 2 遍回到 p0 时 m1 被略过，
  // repeat 原因不能在 skip 处丢失，应落到随后实际发生的 m2#2。
  const doc = base4({
    measures: [
      { id: 'm1', label: '1' }, { id: 'm2', label: '2' }, { id: 'm3', label: '3' },
    ],
    repeats: [{
      id: 'R', start: 0, end: 3, times: 2,
      endings: [{ start: 0, end: 1, passes: [1] }],
    }],
  });
  const r = compileRoadmap(doc);
  assert.equal(r.status, 'ok');
  assert.deepEqual(idsOf(r), ['m1', 'm2', 'm3', 'm2', 'm3']);
  const skip = r.transitions.find((t) => t.kind === 'ending-skip');
  assert.equal(skip.measureId, 'm1');
  assert.equal(skip.pass, 2);
  const m2Second = r.occurrences.find((o) => o.measureId === 'm2' && o.visit === 2);
  assert.equal(m2Second.reason, 'repeat');
  assert.deepEqual(m2Second.passPath, [{ repeatId: 'R', pass: 2 }]);
  // 被略过的 m1 在第二遍没有 occurrence，但它的房子过滤原因可在事件中查到
  assert.equal(r.occurrences.some((o) => o.measureId === 'm1' && o.visit === 2), false);
});

/* ---------------- 6. 首次经过不激活 To Coda / Fine ---------------- */

test('mode 不相符时 ToCoda/Fine 只是标记；al 激活后才生效', () => {
  // 6a. 没有 al=coda 的 DS，To Coda 永不跳转
  const noCoda = base4({
    coda: { C: 3 },
    navigation: { m2: { kind: 'toCoda', target: 'C' } },
  });
  const r1 = compileRoadmap(noCoda);
  assert.equal(r1.status, 'ok');
  assert.equal(r1.stoppedBy, 'end');
  assert.deepEqual(idsOf(r1), ['m1', 'm2', 'm3', 'm4']);
  assert.equal(r1.transitions.some((t) => t.kind === 'coda'), false);

  // 6b. mode=none 时 Fine 不终止
  const noFine = base4({ navigation: { m3: { kind: 'fine' } } });
  const r2 = compileRoadmap(noFine);
  assert.equal(r2.stoppedBy, 'end');
  assert.equal(r2.occurrences.length, 4);
  assert.equal(r2.transitions.some((t) => t.kind === 'fine'), false);

  // 6c. 消费者 fin 场景：m4 的 Fine 第一次因房子被略过、第二次 mode 仍 none 不执行；
  //     m6 的 DC al=fine 跳转后，ignore 余程在 m4 激活 Fine
  const fin = { ...fixture, navigation: { m4: { kind: 'fine' }, m6: { kind: 'dc', al: 'fine' } } };
  const fi = compileRoadmap(fin);
  assert.equal(fi.status, 'ok');
  assert.equal(fi.stoppedBy, 'fine');
  assert.equal(fi.occurrences.length, 11);
  assert.equal(fi.occurrences.at(-1).id, 'm4#2');
  assert.equal(fi.transitions.at(-1).kind, 'fine');
  assert.equal(fi.transitions.at(-1).at, 11);
  assert.ok(fi.transitions.some((t) => t.kind === 'dc' && t.al === 'fine'));
  assert.ok(fi.transitions.some((t) => t.kind === 'ending-skip' && t.measureId === 'm4' && t.pass === 1));

  const fiReplay = compileRoadmap({ ...fin, repeatsAfterJump: 'replay' });
  assert.equal(fiReplay.stoppedBy, 'fine');
  assert.equal(fiReplay.occurrences.length, 14);
});

/* ---------------- 7. Coda 后余程也受跳转策略约束 ---------------- */

test('Coda 跳转后的余程：ignore 只走一遍空栈，replay 重新展开 Q 两遍', () => {
  const measures = Array.from({ length: 8 }, (_, i) => ({ id: `m${i + 1}`, label: String(i + 1) }));
  const doc = {
    measures,
    repeats: [{ id: 'Q', start: 4, end: 8, times: 2, endings: [] }],
    segno: { S: 0 },
    coda: { C: 4 }, // 恰为 Q 的起点边界（允许：非严格内部）
    navigation: {
      m2: { kind: 'ds', target: 'S', al: 'coda' },
      m3: { kind: 'toCoda', target: 'C' },
    },
    repeatsAfterJump: 'ignore',
    maxOccurrences: 512,
  };
  const ig = compileRoadmap(doc);
  assert.equal(ig.status, 'ok');
  assert.equal(ig.occurrences.length, 9);
  assert.deepEqual(idsOf(ig), ['m1', 'm2', 'm1', 'm2', 'm3', 'm5', 'm6', 'm7', 'm8']);
  // To Coda 在 m3（下标4）实际发生后执行，coda 原因保留到跳转目标 m5（下标5）
  assert.equal(ig.occurrences[5].reason, 'coda');
  assert.deepEqual(ig.occurrences[5].passPath, []);

  const rp = compileRoadmap({ ...doc, repeatsAfterJump: 'replay' });
  assert.equal(rp.occurrences.length, 13);
  assert.deepEqual(idsOf(rp), [
    'm1', 'm2', 'm1', 'm2', 'm3', 'm5', 'm6', 'm7', 'm8', 'm5', 'm6', 'm7', 'm8',
  ]);
  assert.equal(rp.occurrences[5].reason, 'coda');
  assert.deepEqual(rp.occurrences[5].passPath, [{ repeatId: 'Q', pass: 1 }]);
  assert.equal(rp.occurrences[9].reason, 'repeat');
  assert.deepEqual(rp.occurrences[9].passPath, [{ repeatId: 'Q', pass: 2 }]);
  const codaEvt = rp.transitions.find((t) => t.kind === 'coda');
  assert.equal(codaEvt.at, 5);
  assert.equal(codaEvt.to, 4);
});

/* ---------------- 8. 悬空目标与引用缺失 ---------------- */

test('目标缺失/位置错误/交叉引用缺失均 invalid 且不产出路线', () => {
  const cases = [
    ['DS 目标不存在', { ...fixture, navigation: { m6: { kind: 'ds', target: 'NOPE', al: 'none' } } }, 'nav.target_missing'],
    ['ToCoda 目标不存在', { ...fixture, navigation: { m2: { kind: 'toCoda', target: 'NOPE' } } }, 'nav.target_missing'],
    ['al=fine 但无 Fine', { ...fixture, navigation: { m6: { kind: 'dc', al: 'fine' } } }, 'nav.al_fine_without_fine'],
    ['al=coda 但无 ToCoda', { ...fixture, navigation: { m6: { kind: 'ds', target: 'S', al: 'coda' } } }, 'nav.al_coda_without_tocoda'],
    ['导航小节不存在', { ...fixture, navigation: { m99: { kind: 'fine' } } }, 'nav.measure_missing'],
    ['Segno 边界越界', { ...fixture, segno: { S: 9 } }, 'mark.boundary_out_of_range'],
    ['Coda 在反复严格内部', { ...fixture, coda: { C: 2 } }, 'mark.inside_repeat'],
    ['DS 目标不在自身小节之前', { ...fixture, segno: { S: 0 }, navigation: { m1: { kind: 'ds', target: 'S', al: 'none' } } }, 'nav.ds_target_not_before'],
    ['ToCoda 目标不在自身小节之后', { ...fixture, coda: { C: 1 }, navigation: { m2: { kind: 'toCoda', target: 'C' } } }, 'nav.coda_target_not_after'],
    ['Segno/Coda 重名', { ...fixture, segno: { X: 0 }, coda: { X: 4 } }, 'mark.name_duplicate'],
    ['DC/DS 超过一个', { ...fixture, navigation: { m2: { kind: 'dc', al: 'none' }, m6: { kind: 'ds', target: 'S', al: 'none' } } }, 'nav.too_many_dc_ds'],
  ];
  for (const [name, input, code] of cases) {
    const r = compileRoadmap(input);
    assert.equal(r.status, 'invalid', `用例「${name}」应 invalid`);
    assert.deepEqual(r.occurrences, [], `用例「${name}」occurrences 必须为空`);
    assert.deepEqual(r.transitions, [], `用例「${name}」transitions 必须为空`);
    assert.equal(r.stoppedBy, null, `用例「${name}」stoppedBy 必须为 null`);
    assert.ok(r.errors.length > 0, `用例「${name}」应有错误`);
    assert.ok(codes(r).includes(code), `用例「${name}」应包含错误码 ${code}，实际 ${codes(r).join(',')}`);
    for (const e of r.errors) {
      assert.equal(typeof e.field, 'string');
      assert.equal(typeof e.code, 'string');
      assert.equal(typeof e.message, 'string');
    }
  }
});

/* ---------------- 9. 结构限制 ---------------- */

test('交叉/相同/深度/房子相交/数量/遍数/房子重叠全部指出位置', () => {
  const crossing = base4({
    repeats: [
      { id: 'A', start: 0, end: 3, times: 2, endings: [] },
      { id: 'B', start: 1, end: 4, times: 2, endings: [] },
    ],
  });
  assert.ok(codes(compileRoadmap(crossing)).includes('repeat.crossing'));

  const identical = base4({
    repeats: [
      { id: 'A', start: 0, end: 4, times: 2, endings: [] },
      { id: 'B', start: 0, end: 4, times: 2, endings: [] },
    ],
  });
  assert.ok(codes(compileRoadmap(identical)).includes('repeat.identical'));

  const m8 = Array.from({ length: 8 }, (_, i) => ({ id: `m${i + 1}`, label: String(i + 1) }));
  const depth3 = {
    measures: m8, segno: {}, coda: {}, navigation: {},
    repeats: [
      { id: 'O', start: 0, end: 8, times: 2, endings: [] },
      { id: 'M', start: 1, end: 7, times: 2, endings: [] },
      { id: 'I', start: 2, end: 6, times: 2, endings: [] },
    ],
  };
  assert.ok(codes(compileRoadmap(depth3)).includes('repeat.depth'));

  const houseCross = {
    measures: m8, segno: {}, coda: {}, navigation: {},
    repeats: [
      { id: 'R', start: 0, end: 8, times: 2, endings: [{ start: 2, end: 6, passes: [1] }] },
      { id: 'Q', start: 2, end: 6, times: 2, endings: [] },
    ],
  };
  assert.ok(codes(compileRoadmap(houseCross)).includes('ending.crosses_nested_repeat'));

  const tooManyMeasures = { ...base4(), measures: Array.from({ length: 17 }, (_, i) => ({ id: `mm${i}`, label: String(i) })) };
  assert.ok(codes(compileRoadmap(tooManyMeasures)).includes('measures.count'));

  const tooManyRepeats = {
    ...base4({ measures: Array.from({ length: 16 }, (_, i) => ({ id: `m${i + 1}`, label: String(i + 1) })) }),
    repeats: [0, 2, 4, 6, 8].map((s, i) => ({ id: `R${i}`, start: s, end: s + 2, times: 2, endings: [] })),
  };
  assert.ok(codes(compileRoadmap(tooManyRepeats)).includes('repeats.count'));

  const badTimes = base4({ repeats: [{ id: 'R', start: 0, end: 2, times: 4, endings: [] }] });
  assert.ok(codes(compileRoadmap(badTimes)).includes('repeat.times_bad'));

  const badPasses = [
    { start: 0, end: 1, passes: [] },
    { start: 0, end: 1, passes: [1, 1] },
    { start: 0, end: 1, passes: [3] },
  ];
  for (const endings of badPasses) {
    const doc = base4({ repeats: [{ id: 'R', start: 0, end: 4, times: 2, endings: [endings] }] });
    assert.ok(compileRoadmap(doc).status === 'invalid');
  }

  const overlapEndings = base4({
    repeats: [{
      id: 'R', start: 0, end: 4, times: 2,
      endings: [{ start: 0, end: 2, passes: [1] }, { start: 1, end: 3, passes: [2] }],
    }],
  });
  assert.ok(codes(compileRoadmap(overlapEndings)).includes('ending.overlap'));

  for (const badBudget of [0, 513, 1.5]) {
    const r = compileRoadmap({ ...fixture, maxOccurrences: badBudget });
    assert.equal(r.status, 'invalid');
    assert.ok(codes(r).includes('budget_bad'));
  }

  // 合法的同起点/同终点真包含与共享边界必须通过
  const sameStart = compileRoadmap(base4({
    repeats: [
      { id: 'O', start: 0, end: 4, times: 2, endings: [] },
      { id: 'I', start: 0, end: 2, times: 2, endings: [] },
    ],
  }));
  assert.equal(sameStart.status, 'ok', JSON.stringify(sameStart.errors));
  const sameEnd = compileRoadmap(base4({
    repeats: [
      { id: 'O', start: 0, end: 4, times: 2, endings: [] },
      { id: 'I', start: 2, end: 4, times: 2, endings: [] },
    ],
  }));
  assert.equal(sameEnd.status, 'ok', JSON.stringify(sameEnd.errors));
});

/* ---------------- 10. 路线预算 ---------------- */

test('maxOccurrences：超预算返回 limit 与恰好预算前缀；恰好相等仍 ok', () => {
  const lim3 = compileRoadmap({ ...fixture, maxOccurrences: 3 });
  assert.equal(lim3.status, 'limit');
  assert.equal(lim3.occurrences.length, 3);
  assert.equal(lim3.stoppedBy, null);
  assert.deepEqual(idsOf(lim3), ['m1', 'm2', 'm3']);
  assert.ok(codes(lim3).includes('budget.exceeded'));
  assert.deepEqual(Object.keys(lim3), ['status', 'occurrences', 'transitions', 'stoppedBy', 'errors']);

  const lim11 = compileRoadmap({ ...fixture, maxOccurrences: 11 });
  assert.equal(lim11.status, 'limit');
  assert.equal(lim11.occurrences.length, 11);

  const exact12 = compileRoadmap({ ...fixture, maxOccurrences: 12 });
  assert.equal(exact12.status, 'ok');
  assert.equal(exact12.stoppedBy, 'end');
  assert.equal(exact12.occurrences.length, 12);

  const fin = { ...fixture, navigation: { m4: { kind: 'fine' }, m6: { kind: 'dc', al: 'fine' } } };
  const exactFine = compileRoadmap({ ...fin, maxOccurrences: 11 });
  assert.equal(exactFine.status, 'ok');
  assert.equal(exactFine.stoppedBy, 'fine');
  assert.equal(exactFine.occurrences.length, 11);
});

/* ---------------- 11. HTTP：请求处理器 + 版本持久化 ---------------- */

class MockReq extends EventEmitter {
  constructor({ method = 'GET', url = '/', body } = {}) {
    super();
    this.method = method;
    this.url = url;
    this.headers = {};
    if (body !== undefined) {
      const payload = Buffer.from(typeof body === 'string' ? body : JSON.stringify(body));
      this.headers['content-length'] = String(payload.length);
      queueMicrotask(() => { this.emit('data', payload); this.emit('end'); });
    } else {
      queueMicrotask(() => this.emit('end'));
    }
  }
}

class MockRes extends EventEmitter {
  constructor() {
    super();
    this.statusCode = 200;
    this.headers = {};
    this.chunks = [];
    this.ended = false;
  }
  setHeader(k, v) { this.headers[k] = v; }
  writeHead(code, h) { this.statusCode = code; if (h) Object.assign(this.headers, h); }
  write(chunk) { if (chunk !== undefined && chunk !== null) this.chunks.push(Buffer.from(chunk)); return true; }
  end(chunk) {
    if (chunk !== undefined && chunk !== null) this.chunks.push(Buffer.from(chunk));
    this.ended = true;
    queueMicrotask(() => this.emit('finish'));
  }
  get body() { return Buffer.concat(this.chunks).toString('utf8'); }
  get json() { return JSON.parse(this.body); }
}

async function callHandler(handler, opts) {
  const req = new MockReq(opts);
  const res = new MockRes();
  // 必须在调用 handler 前挂上 finish（mock 的 end 会用微任务发 finish）
  const done = new Promise((resolve) => {
    const timer = setTimeout(() => resolve(res), 3000);
    res.once('finish', () => { clearTimeout(timer); resolve(res); });
  });
  await handler(req, res);
  return await done;
}

test('HTTP API：seed/health/版本增改查/静态页面与 core/404', async (t) => {
  const dataDir = mkdtempSync(path.join(os.tmpdir(), 'roadmap-http-'));
  t.after(() => rmSync(dataDir, { recursive: true, force: true }));
  const handler = createRequestHandler({ dataDir, root: REPO_ROOT });

  let res = await callHandler(handler, { method: 'GET', url: '/api/health' });
  assert.equal(res.statusCode, 200);
  assert.equal(res.json.ok, true);

  res = await callHandler(handler, { method: 'GET', url: '/api/seed' });
  assert.equal(res.statusCode, 200);
  assert.equal(res.json.measures.length, 6);
  assert.equal(compileRoadmap(res.json).status, 'ok');

  res = await callHandler(handler, { method: 'GET', url: '/api/versions' });
  assert.equal(res.statusCode, 200);
  assert.deepEqual(res.json, []);

  res = await callHandler(handler, { method: 'POST', url: '/api/versions', body: { name: '测试版本 A', input: fixture } });
  assert.equal(res.statusCode, 201);
  const created = res.json;
  assert.ok(typeof created.id === 'string' && created.id.length > 8);
  assert.equal(created.name, '测试版本 A');
  assert.ok(created.createdAt && created.updatedAt);
  assert.ok(existsSync(path.join(dataDir, `${created.id}.json`)));

  res = await callHandler(handler, { method: 'GET', url: '/api/versions' });
  assert.equal(res.json.length, 1);
  assert.equal(res.json[0].id, created.id);
  assert.equal(res.json[0].measureCount, 6);

  res = await callHandler(handler, { method: 'GET', url: `/api/versions/${created.id}` });
  assert.equal(res.statusCode, 200);
  assert.deepEqual(res.json.input, fixture);

  const updatedInput = { ...fixture, maxOccurrences: 7 };
  res = await callHandler(handler, { method: 'PUT', url: `/api/versions/${created.id}`, body: { name: '改名版本 A2', input: updatedInput } });
  assert.equal(res.statusCode, 200);
  assert.equal(res.json.name, '改名版本 A2');
  assert.equal(res.json.input.maxOccurrences, 7);

  res = await callHandler(handler, { method: 'GET', url: `/api/versions/${created.id}` });
  assert.equal(res.json.name, '改名版本 A2');
  assert.equal(res.json.input.maxOccurrences, 7);

  res = await callHandler(handler, { method: 'POST', url: '/api/versions', body: { name: '版本 B', input: base4() } });
  assert.equal(res.statusCode, 201);
  const second = res.json;
  res = await callHandler(handler, { method: 'GET', url: '/api/versions' });
  assert.equal(res.json.length, 2);
  assert.ok(res.json[0].updatedAt >= res.json[1].updatedAt); // 最新在前

  res = await callHandler(handler, { method: 'GET', url: '/api/versions/missing-id' });
  assert.equal(res.statusCode, 404);
  assert.equal(res.json.error, 'version_not_found');

  res = await callHandler(handler, { method: 'PUT', url: '/api/versions/missing-id', body: { input: base4() } });
  assert.equal(res.statusCode, 404);

  res = await callHandler(handler, { method: 'POST', url: '/api/versions', body: { name: '坏请求' } });
  assert.equal(res.statusCode, 400);

  res = await callHandler(handler, { method: 'GET', url: '/' });
  assert.equal(res.statusCode, 200);
  assert.ok(res.headers['content-type'].includes('text/html'));
  assert.ok(res.body.includes('id="score-svg"'));
  assert.ok(res.body.includes('/app.js'));

  res = await callHandler(handler, { method: 'GET', url: '/app.js' });
  assert.equal(res.statusCode, 200);
  assert.ok(res.headers['content-type'].includes('text/javascript'));
  assert.ok(res.body.includes("from '/src/core.mjs'"));

  res = await callHandler(handler, { method: 'GET', url: '/styles.css' });
  assert.equal(res.statusCode, 200);
  assert.ok(res.headers['content-type'].includes('text/css'));
  assert.ok(res.body.includes('--accent'));

  res = await callHandler(handler, { method: 'GET', url: '/src/core.mjs' });
  assert.equal(res.statusCode, 200);
  assert.ok(res.body.includes('export function compileRoadmap'));

  res = await callHandler(handler, { method: 'GET', url: '/no-such-path' });
  assert.equal(res.statusCode, 404);

  // createServer 接线正确且不监听端口（测试进程内不 bind）
  const server = createServer({ dataDir, root: REPO_ROOT });
  assert.ok(server instanceof http.Server);
  server.close();
});

test('HTTP 持久化：用新存储实例重开同一数据目录，版本仍在且可编辑恢复', async (t) => {
  const dataDir = mkdtempSync(path.join(os.tmpdir(), 'roadmap-reopen-'));
  t.after(() => rmSync(dataDir, { recursive: true, force: true }));
  // 使用 DS al=none 变体 + replay：该口径完整展开为 16 次，便于证明恢复的是可编译版本
  const reopenDoc = {
    ...fixture,
    navigation: { m6: { kind: 'ds', target: 'S', al: 'none' } },
    repeatsAfterJump: 'replay',
  };
  const handler1 = createRequestHandler({ dataDir, root: REPO_ROOT });
  const res = await callHandler(handler1, {
    method: 'POST', url: '/api/versions',
    body: { name: '重开测试', input: reopenDoc },
  });
  assert.equal(res.statusCode, 201);
  const id = res.json.id;

  // 模拟服务重启：全新 store/handler 指向同一目录
  const store2 = createStore(dataDir);
  const list = store2.list();
  assert.equal(list.length, 1);
  assert.equal(list[0].id, id);
  const record = store2.get(id);
  assert.equal(record.name, '重开测试');
  assert.equal(record.input.repeatsAfterJump, 'replay');
  assert.equal(compileRoadmap(record.input).occurrences.length, 16); // 保存的版本可重新编译

  const files = readdirSync(dataDir).filter((f) => f.endsWith('.json'));
  assert.ok(files.includes(`${id}.json`));

  const handler2 = createRequestHandler({ dataDir, root: REPO_ROOT });
  const got = await callHandler(handler2, { method: 'GET', url: `/api/versions/${id}` });
  assert.equal(got.statusCode, 200);
  assert.equal(got.json.input.repeatsAfterJump, 'replay');
});
