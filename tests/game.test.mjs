import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Rat, R, parseMatrix } from '../src/rat.mjs';
import { solveLinear, feasibleRegion } from '../src/linsolve.mjs';
import {
  EXAMPLES,
  analyzeGame,
  analyzeExample,
  analyzeLock,
  verifyNE,
  solutionDigest,
  diffDigest,
  brGraph2x2,
  subsets,
} from '../src/game.mjs';

const Q = (s) => Rat.parse(s);

test('Rat 精确运算：分数与小数不产生浮点误差', () => {
  assert.ok(R(1, 3).add(R(1, 6)).eq(R(1, 2)));
  assert.ok(Q('0.1').add(Q('0.2')).eq(R(3, 10)));
  assert.ok(Q('0.1').add(Q('0.2')).toString() === '3/10');
  assert.ok(Q('-1/2').mul(Q('2/3')).eq(R(-1, 3)));
  assert.ok(Q('1/2').div(Q('1/4')).eq(R(2)));
  assert.equal(Q('0.5').toString(), '1/2');
  assert.equal(Q('.25').toString(), '1/4');
  assert.equal(Q('-3').toString(), '-3');
  assert.ok(R(2, 4).eq(R(1, 2))); // 约分
  assert.equal(new Rat(1, -2).toString(), '-1/2'); // 分母转正
  assert.throws(() => R(1, 0));
});

test('Rat 比较与符号', () => {
  assert.ok(Q('1/3').lt(Q('1/2')));
  assert.ok(Q('-0.01').sign() === -1);
  assert.ok(Q('0').isZero());
  assert.equal(Q('2/5').toNumber(), 0.4);
});

test('parseMatrix 收集解析错误而不抛', () => {
  const { matrix, errors } = parseMatrix([['1', 'x'], ['1/2', '-0.25']]);
  assert.equal(errors.length, 1);
  assert.equal(errors[0].j, 1);
  assert.ok(matrix[1][1].eq(R(-1, 4)));
});

test('solveLinear：唯一解 / 恒等欠定 / 矛盾', () => {
  // x + y = 1; x - y = 0 → x=y=1/2
  const s1 = solveLinear(
    [
      [R(1), R(1)],
      [R(1), R(-1)],
    ],
    [R(1), R(0)],
  );
  assert.ok(s1.consistent);
  assert.ok(s1.x0[0].eq(R(1, 2)) && s1.x0[1].eq(R(1, 2)));
  assert.equal(s1.basis.length, 0);

  // 只有归一化一行：自由维 2
  const s2 = solveLinear([[R(1), R(1), R(1)]], [R(1)]);
  assert.ok(s2.consistent);
  assert.equal(s2.basis.length, 2);
  assert.ok(s2.x0[0].eq(R(1)));

  // 矛盾：x=1 与 x=2
  const s3 = solveLinear([[R(1)], [R(1)]], [R(1), R(2)]);
  assert.equal(s3.consistent, false);
  assert.ok(s3.contradictionRhs.eq(R(1)) || s3.contradictionRhs.eq(R(-1)));
});

test('feasibleRegion：一维区间端点精确', () => {
  // t >= 2/5 且 t <= 1
  const r = feasibleRegion(1, [
    { f0: R(-2, 5), f: [R(1)] }, // -2/5 + t >= 0 → t >= 2/5
    { f0: R(1), f: [R(-1)] }, // 1 - t >= 0 → t <= 1
  ]);
  assert.equal(r.type, 'segment');
  assert.ok(r.lo.eq(R(2, 5)));
  assert.ok(r.hi.eq(R(1)));
});

test('feasibleRegion：二维非负单纯形切成三角形', () => {
  // x=(1-t1-t2, t1, t2)，非负三约束
  const r = feasibleRegion(2, [
    { f0: R(1), f: [R(-1), R(-1)] },
    { f0: R(0), f: [R(1), R(0)] },
    { f0: R(0), f: [R(0), R(1)] },
  ]);
  assert.equal(r.type, 'polygon');
  assert.equal(r.hull.length, 3);
});

test('subsets 数量正确且非空', () => {
  assert.equal(subsets(2).length, 3);
  assert.equal(subsets(3).length, 7);
});

// ---------- 三个内置例子 ----------

test('例1 猜硬币：无纯策略，唯一混合 1/2', () => {
  const { game } = analyzeExample('pennies');
  assert.equal(game.pureNE.length, 0);
  const retained = game.candidates.filter((c) => c.verdict === 'retain');
  assert.equal(retained.length, 1);
  const c = retained[0];
  assert.equal(c.id, 'R12C12');
  assert.equal(c.kind, 'point');
  assert.ok(c.p.region.verticesFull[0][0].eq(R(1, 2)));
  assert.ok(c.p.region.verticesFull[0][1].eq(R(1, 2)));
  assert.ok(c.q.region.verticesFull[0][0].eq(R(1, 2)));
  assert.ok(c.q.region.verticesFull[0][1].eq(R(1, 2)));
  // 所有被剔除候选都给出了逐项理由
  for (const c of game.candidates.filter((x) => x.verdict === 'reject')) {
    assert.ok(c.reasons.length > 0, `${c.id} 缺少剔除理由`);
  }
  // 独立复核均衡点
  const p = c.p.region.verticesFull[0];
  const q = c.q.region.verticesFull[0];
  assert.ok(verifyNE(game.A, game.B, p, q).ok);
});

test('例2 性别战：两个纯均衡 + 唯一混合 (3/4,1/4) 与 (1/4,3/4)', () => {
  const { game } = analyzeExample('bos');
  const pure = game.pureNE.map((e) => `${e.i}-${e.j}`).sort();
  assert.deepEqual(pure, ['0-0', '1-1']);
  const retained = game.candidates.filter((c) => c.verdict === 'retain');
  const ids = retained.map((c) => c.id).sort();
  assert.deepEqual(ids, ['R12C12', 'R1C1', 'R2C2']); // 字典序：'R12…' < 'R1C…'
  const mixed = retained.find((c) => c.id === 'R12C12');
  assert.ok(mixed.p.region.verticesFull[0][0].eq(R(3, 4)));
  assert.ok(mixed.p.region.verticesFull[0][1].eq(R(1, 4)));
  assert.ok(mixed.q.region.verticesFull[0][0].eq(R(1, 4)));
  assert.ok(mixed.q.region.verticesFull[0][1].eq(R(3, 4)));
  // 集内等收益证据：行 U/D 对 q 的期望都为 3/2
  const q = mixed.q.region.verticesFull[0];
  const uU = game.A[0].reduce((s, a, j) => s.add(a.mul(q[j])), R(0));
  const uD = game.A[1].reduce((s, a, j) => s.add(a.mul(q[j])), R(0));
  assert.ok(uU.eq(R(3, 2)) && uD.eq(R(3, 2)));
  assert.ok(verifyNE(game.A, game.B, mixed.p.region.verticesFull[0], q).ok);
  // 纯均衡格子通过独立复核
  for (const e of game.pureNE) {
    const p = [R(0), R(0)];
    const qq = [R(0), R(0)];
    p[e.i] = R(1);
    qq[e.j] = R(1);
    assert.ok(verifyNE(game.A, game.B, p, qq).ok);
  }
});

test('例3 退化线段：三条精确线段与共享端点', () => {
  const { game } = analyzeExample('degenerate');
  assert.deepEqual(game.pureNE.map((e) => `${e.i}-${e.j}`).sort(), ['0-0', '1-1']);
  const retained = game.candidates.filter((c) => c.verdict === 'retain');
  assert.equal(retained.length, 5); // 2 纯 + 3 线段候选

  const top = retained.find((c) => c.id === 'R12C1'); // q=列1，p1∈[2/5,1]
  assert.equal(top.q.region.type, 'point');
  assert.ok(top.q.region.verticesFull[0][0].eq(R(1)));
  assert.equal(top.p.region.type, 'segment');
  const pTop = top.p.region.verticesFull;
  const pTopCoords = pTop.map((v) => v[0]);
  assert.ok(pTopCoords.some((x) => x.eq(R(2, 5))));
  assert.ok(pTopCoords.some((x) => x.eq(R(1))));

  const bottom = retained.find((c) => c.id === 'R12C2'); // q=列2，p1∈[0,2/5]
  const pBotCoords = bottom.p.region.verticesFull.map((v) => v[0]);
  assert.ok(pBotCoords.some((x) => x.eq(R(0))));
  assert.ok(pBotCoords.some((x) => x.eq(R(2, 5))));

  const vert = retained.find((c) => c.id === 'R12C12'); // p1=2/5，q1∈[0,1]
  assert.ok(vert.p.region.verticesFull[0][0].eq(R(2, 5)));
  assert.equal(vert.q.region.type, 'segment');
  const qCoords = vert.q.region.verticesFull.map((v) => v[0]);
  assert.ok(qCoords.some((x) => x.eq(R(0))) && qCoords.some((x) => x.eq(R(1))));

  // 所有线段顶点组合都通过独立 NE 复核（端点不是“随机点”，全部合法）
  for (const c of retained) {
    for (const pv of c.p.region.verticesFull) {
      for (const qv of c.q.region.verticesFull) {
        const v = verifyNE(game.A, game.B, pv, qv);
        assert.ok(
          v.ok,
          `${c.id} 顶点组合不是 NE: rowGain=[${v.rowDeviation.map((d) => d.gain.toString()).join(',')}] colGain=[${v.colDeviation.map((d) => d.gain.toString()).join(',')}]`,
        );
      }
    }
  }

  // BR 图数据包含 Z 形三条均衡矩形
  const g = brGraph2x2(game);
  assert.equal(g.row.identity, true); // 行收益两行完全相同
  assert.ok(g.col.root.eq(R(2, 5)));
  assert.equal(g.eqShapes.length, 5); // 每个保留候选一个 shape（纯点退化为矩形）
});

// ---------- 支持集约束 / 边界概率 / 禁止裁零 ----------

test('负值解必须剔除且不得裁零：占优行的伪全支持集', () => {
  // A=[[3,1],[0,0]]：行0 严格占优；无差异代数根 q1=-1/2（在概率域外）。
  // B=[[2,0],[0,2]]：只有 (行1,列1) 即 (0,0) 是纯均衡。
  const A = [
    [R(3), R(1)],
    [R(0), R(0)],
  ];
  const B = [
    [R(2), R(0)],
    [R(0), R(2)],
  ];
  const game = analyzeGame(A, B);
  assert.deepEqual(game.pureNE.map((e) => `${e.i}-${e.j}`), ['0-0']);

  const full = game.candidates.find((c) => c.id === 'R12C12');
  assert.equal(full.verdict, 'reject');
  const qProblem = full.q.problems.find((p) => p.kind === 'negative-prob');
  assert.ok(qProblem, '应报告 q 的负值问题');
  assert.ok(qProblem.message.includes('-1/2'), `实际消息: ${qProblem.message}`);
  assert.ok(full.reasons.some((r) => r.includes('裁零')), '理由必须明确说明不裁零');

  // 任何保留候选都不得含负坐标
  for (const c of game.candidates.filter((x) => x.verdict === 'retain')) {
    for (const f of [c.p, c.q]) {
      for (const v of f.region.verticesFull) {
        assert.ok(v.every((x) => x.ge(R(0))), `${c.id} 保留候选出现负概率`);
      }
    }
  }
  // 纯均衡候选保留且复核通过
  const pure = game.candidates.find((c) => c.id === 'R1C1');
  assert.equal(pure.verdict, 'retain');
  assert.ok(verifyNE(A, B, pure.p.region.verticesFull[0], pure.q.region.verticesFull[0]).ok);
});

test('3×3 石头剪刀布：全支持集唯一均匀混合，49 个支持对全部可算且不变量成立', () => {
  const A = [
    [R(0), R(-1), R(1)],
    [R(1), R(0), R(-1)],
    [R(-1), R(1), R(0)],
  ];
  const B = A.map((row) => row.map((x) => x.neg())); // 零和
  const game = analyzeGame(A, B);
  assert.equal(game.candidates.length, 49);
  assert.equal(game.pureNE.length, 0);
  const full = game.candidates.find((c) => c.id === 'R123C123');
  assert.equal(full.verdict, 'retain');
  for (const v of full.p.region.verticesFull[0]) assert.ok(v.eq(R(1, 3)));
  for (const v of full.q.region.verticesFull[0]) assert.ok(v.eq(R(1, 3)));
  assert.ok(verifyNE(A, B, full.p.region.verticesFull[0], full.q.region.verticesFull[0]).ok);

  // 2×2 子支持 {1,2}×{1,2} 的无差异方程矛盾（一个策略在子博弈中占优）
  const sub = game.candidates.find((c) => c.id === 'R12C12');
  assert.equal(sub.verdict, 'reject');
  assert.ok(sub.reasons.some((r) => r.includes('矛盾') || r.includes('无解') || r.includes('冲突')));

  // 所有保留候选的所有顶点组合都是真 NE（全局不变量）
  let checked = 0;
  for (const c of game.candidates.filter((x) => x.verdict === 'retain')) {
    for (const pv of c.p.region.verticesFull) {
      for (const qv of c.q.region.verticesFull) {
        assert.ok(verifyNE(A, B, pv, qv).ok, `${c.id} 顶点复核失败`);
        checked++;
      }
    }
  }
  assert.ok(checked >= 1);
});

test('边界概率：性别战混合点锁定到均衡值成功，锁定偏离值给出失效约束', () => {
  const { game } = analyzeExample('bos');
  const mixed = game.candidates.find((c) => c.id === 'R12C12');

  // 锁定 q₁ = 1/4（均衡值）→ 剩余集合为点且通过
  const okLock = analyzeLock(game, 'R12C12', 'q', 0, Q('1/4'));
  assert.equal(okLock.lockedFactor.status, 'ok');
  assert.equal(okLock.lockedFactor.region.type, 'point');
  assert.ok(okLock.lockedFactor.region.verticesFull[0][0].eq(R(1, 4)));
  assert.equal(okLock.lockInfo.mismatch, false);

  // 锁定 q₁ = 1/2（偏离）→ 方程冲突，报告精确期望值与差值
  const badLock = analyzeLock(game, 'R12C12', 'q', 0, Q('1/2'));
  assert.equal(badLock.lockInfo.mismatch, true);
  assert.ok(badLock.lockInfo.expected.eq(R(1, 4)));
  assert.ok(badLock.lockInfo.diff.eq(R(1, 4))); // 1/2 - 1/4 = 1/4
  assert.equal(badLock.lockedFactor.consistent, false);
  assert.ok(badLock.lockedFactor.problems[0].message.includes('矛盾'));

  // 锁定 p₁ = 3/4 也成功
  const pLock = analyzeLock(game, 'R12C12', 'p', 0, Q('3/4'));
  assert.equal(pLock.lockedFactor.status, 'ok');
});

test('退化线段上的锁定切片：锁中段把线段切成点；锁支持集外坐标冲突', () => {
  const { game } = analyzeExample('degenerate');
  const vert = game.candidates.find((c) => c.id === 'R12C12');
  // q 因子原是线段 q1∈[0,1]；锁 q1=1/2 → 唯一 q=(1/2,1/2)
  const lock = analyzeLock(game, 'R12C12', 'q', 0, Q('1/2'));
  assert.equal(lock.lockedFactor.region.type, 'point');
  assert.ok(lock.lockedFactor.region.verticesFull[0][0].eq(R(1, 2)));
  assert.ok(lock.lockedFactor.region.verticesFull[0][1].eq(R(1, 2)));

  // 锁 q1=3/10（线段内部任意值）都可行
  const lock2 = analyzeLock(game, 'R12C12', 'q', 0, Q('3/10'));
  assert.equal(lock2.lockedFactor.status, 'ok');
  assert.ok(lock2.lockedFactor.region.verticesFull[0][0].eq(R(3, 10)));

  // 在候选 R12C1（列支持只有列1）上锁定集外列2 的概率为 1 → 结构性冲突
  const top = game.candidates.find((c) => c.id === 'R12C1');
  const outLock = analyzeLock(game, 'R12C1', 'q', 1, Q('1'));
  assert.equal(outLock.lockInfo.kind, 'outside-support');
  assert.equal(outLock.lockInfo.conflict, true);
  assert.equal(outLock.lockedFactor, null);

  // 锁一个越界概率 1.5 → 非负约束失效，剩余集合为空并列出失效项
  const over = analyzeLock(game, 'R12C12', 'q', 0, Q('3/2'));
  assert.equal(over.lockedFactor.status, 'bad');
  assert.equal(over.lockedFactor.region.type, 'empty');
  assert.ok(over.lockedFactor.problems.length > 0);
});

test('旧解对照 diffDigest 能识别纯均衡增减与候选变化', () => {
  const pennies = solutionDigest(analyzeExample('pennies').game);
  const bos = solutionDigest(analyzeExample('bos').game);
  const d = diffDigest(pennies, bos);
  assert.deepEqual(d.pureAdded.sort(), ['1-1', '2-2']); // bos 的 (行1,列1) 与 (行2,列2)
  assert.deepEqual(d.pureRemoved, []);
  const mixed = d.candidates.find((c) => c.id === 'R12C12');
  assert.ok(mixed);
  // pennies 与 bos 的全支持混合概率不同 → changed
  assert.equal(mixed.change, 'changed');
});

test('EXAMPLES 元数据与 request 的三例子要求一致', () => {
  assert.equal(EXAMPLES.length, 3);
  assert.ok(EXAMPLES.map((e) => e.id).includes('pennies'));
  assert.ok(EXAMPLES.map((e) => e.id).includes('bos'));
  assert.ok(EXAMPLES.map((e) => e.id).includes('degenerate'));
  for (const ex of EXAMPLES) {
    assert.ok(ex.m <= 3 && ex.n <= 3);
    assert.equal(ex.A.length, ex.m);
    assert.equal(ex.B.length, ex.m);
    assert.ok(ex.A.every((r) => r.length === ex.n));
  }
});
