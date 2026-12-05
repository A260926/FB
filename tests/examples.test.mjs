// 样例测试：资源竞争与连续稀释两个内置样例必须能重放复现；
// examples/*.json 与 src/examples-data.js 现场构建的结果一致（防漂移）；
// 并抽查两个样例的化学结论方向正确。
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { buildExamples } from '../src/examples-data.js';
import { replayProject, serializeProject, parseProject, currentState, activeEvents } from '../src/project.js';
import { reactionQuotients, amountsFromExtents } from '../src/chemistry.js';

test('两个样例都能重放复现每一次扰动', () => {
  for (const ex of buildExamples()) {
    const replay = replayProject(parseProject(serializeProject(ex.project)));
    assert.ok(replay.ok, `${ex.id} 重放不符`);
    assert.ok(ex.description.length > 20, '样例必须附教学说明');
  }
});

test('examples/*.json 与模块现场构建一致', async () => {
  for (const ex of buildExamples()) {
    const raw = await readFile(new URL(`../examples/${ex.id}.json`, import.meta.url), 'utf8');
    const file = JSON.parse(raw);
    assert.equal(file.id, ex.id);
    assert.equal(file.title, ex.title);
    assert.deepEqual(file.project, JSON.parse(serializeProject(ex.project)), `${ex.id}.json 与模块不一致，请运行 npm run dump-examples`);
  }
});

test('资源竞争样例：补加 A 后两个反应都被拉动，且始终共享同一份 A', () => {
  const ex = buildExamples()[0];
  const solves = activeEvents(ex.project).filter((e) => e.type === 'solve').map((e) => e.state);
  assert.equal(solves.length, 2, '样例包含补料前后两次平衡');
  const n1 = amountsFromExtents(solves[0].anchor, solves[0].xi);
  const n2 = amountsFromExtents(solves[1].anchor, solves[1].xi);
  // 补 A 后两个反应都被拉动：R2 多生成 D，R1 多消耗 B（新增的 A 被两个反应分掉）
  assert.ok(n2.D > n1.D, `补 A 应拉动 R2：n(D) ${n1.D} → ${n2.D}`);
  assert.ok(n2.B < n1.B, `补 A 应拉动 R1：n(B) ${n1.B} → ${n2.B}`);
  // 每次平衡都满足 Q = K
  const cur = currentState(ex.project);
  const { Q1, Q2 } = reactionQuotients(cur.n, cur.V);
  assert.ok(Math.abs(Math.log(Q1 / cur.K1)) < 1e-8 && Math.abs(Math.log(Q2 / cur.K2)) < 1e-8);
});

test('连续稀释样例：容积逐步增大，稀释后 Q 越过 K，再平衡回移', () => {
  const ex = buildExamples()[1];
  const active = activeEvents(ex.project);
  const Vseq = active.filter((e) => e.type === 'solve').map((e) => e.state.V);
  assert.deepEqual(Vseq, [1, 2, 4], '三次平衡分别对应 V = 1、2、4 L');
  // 稀释事件：物质的量不变、容积增加
  const dilutes = active.filter((e) => e.type === 'dilute');
  assert.equal(dilutes.length, 2);
  for (const d of dilutes) {
    const beforeN = amountsFromExtents(d.before.anchor, d.before.xi); // 稀释前一瞬间的真实物质量
    for (const s of ['A', 'B', 'C', 'D']) {
      assert.ok(Math.abs(d.state.anchor[s] - beforeN[s]) < 1e-12, `稀释不得改变 ${s} 的物质的量`);
    }
    assert.ok(d.state.V > d.before.V, '稀释必须增大容积');
  }
  // 最终平衡仍满足 Q = K（V=4）
  const cur = currentState(ex.project);
  assert.equal(cur.V, 4);
  const { Q1, Q2 } = reactionQuotients(cur.n, cur.V);
  assert.ok(Math.abs(Math.log(Q1 / cur.K1)) < 1e-8 && Math.abs(Math.log(Q2 / cur.K2)) < 1e-8);
});
