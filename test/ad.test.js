// 自动微分教学台测试：
// 1) 反向贡献累加（共享节点 / 同一节点多槽边 / 跨下游节点）
// 2) 双输出加权 VJP（权重种子，不能只留最后梯度）
// 3) max 等值不可导与左右分支
// 4) 中心差分只在可导点对照
// 5) Studio 节点改版与旧带失效、快照保留、序列化恢复
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

import {
  createGraph, addNode, addEdge, addOutput, setInputValue, topoOrder,
} from '../src/model.js';
import { computeRun, diffCheckInput, diffCheckAll, centralDifference, fmt } from '../src/ad.js';
import { Studio } from '../src/studio.js';
import { buildPreset, PRESETS } from '../src/presets.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.join(here, '..');

function approx(actual, expected, tol = 1e-9) {
  assert.ok(Number.isFinite(actual), `expected finite number, got ${actual}`);
  assert.ok(
    Math.abs(actual - expected) <= tol * Math.max(1, Math.abs(expected)),
    `expected ${actual} ≈ ${expected} (tol ${tol})`,
  );
}

// 复现 fixtures/sample.json：u=x*x; f=u+u，x=3 → f=18, df/dx=12。
function buildSampleGraph() {
  const g = createGraph();
  const x = addNode(g, 'input', { id: 'x', label: 'x', value: 3 });
  const u = addNode(g, 'square', { id: 'u', label: 'u' });
  const f = addNode(g, 'add', { id: 'f', label: 'f' });
  addEdge(g, { from: 'x', to: 'u', slot: 0, id: 'e_xu' });
  addEdge(g, { from: 'u', to: 'f', slot: 0, id: 'e_uf0' });
  addEdge(g, { from: 'u', to: 'f', slot: 1, id: 'e_uf1' });
  addOutput(g, 'f', 1);
  return g;
}

test('公开样例 sample.json：u=x², f=u+u 在 x=3 得 f=18、df/dx=12', async () => {
  const sample = JSON.parse(await readFile(path.join(repoRoot, 'fixtures/sample.json'), 'utf8'));
  assert.equal(sample.expression, 'u=x*x;f=u+u');
  const g = buildSampleGraph();
  const run = computeRun(g, { seq: 1 });

  assert.equal(run.values.u, 9);
  assert.equal(run.values.f, sample.expectedF);
  assert.equal(run.values.f, 18);
  assert.equal(run.adjoints.f, 1);
  // f=u+u 的两条边各向 u 贡献 1，必须累加为 2（而不是最后一个 1）。
  assert.equal(run.adjoints.u, 2);
  assert.equal(run.adjoints.x, sample.expectedDerivative);
  assert.equal(run.adjoints.x, 12);
  assert.equal(run.L, 18);

  // 反向步骤 f：一个步内两条同源于 u 的贡献，分组 count=2、合计 2。
  const fStep = run.bsteps.find((s) => s.nodeId === 'f');
  assert.equal(fStep.contributions.length, 2);
  assert.deepEqual(fStep.contributions.map((c) => c.add), [1, 1]);
  const group = fStep.sameFromGroups.find((gr) => gr.fromId === 'u');
  assert.ok(group, 'u 应被识别为同一来源的多条边组');
  assert.equal(group.count, 2);
  assert.equal(group.sum, 2);
  assert.equal(group.contributions[1].accumulated, 2);

  // 反向步骤 u：g=2，局部导 2x=6，向 x 贡献 12。
  const uStep = run.bsteps.find((s) => s.nodeId === 'u');
  assert.equal(uStep.upstream, 2);
  assert.equal(uStep.contributions[0].localGrad, 6);
  assert.equal(uStep.contributions[0].add, 12);
});

test('共享中间结果被两个不同下游使用：dL/du = 1+2 = 3，dL/dx = 18', () => {
  const g = createGraph();
  const x = addNode(g, 'input', { id: 'x', label: 'x', value: 3 });
  const u = addNode(g, 'square', { id: 'u', label: 'u' });
  const c1 = addNode(g, 'input', { id: 'c1', label: '1', value: 1, constant: true });
  const c2 = addNode(g, 'input', { id: 'c2', label: '2', value: 2, constant: true });
  const a = addNode(g, 'add', { id: 'a', label: 'a=u+1' });
  const b = addNode(g, 'mul', { id: 'b', label: 'b=u*2' });
  const y = addNode(g, 'add', { id: 'y', label: 'y=a+b' });

  addEdge(g, { from: 'x', to: 'u', slot: 0 });
  addEdge(g, { from: 'u', to: 'a', slot: 0 });
  addEdge(g, { from: 'c1', to: 'a', slot: 1 });
  addEdge(g, { from: 'u', to: 'b', slot: 0 });
  addEdge(g, { from: 'c2', to: 'b', slot: 1 });
  addEdge(g, { from: 'a', to: 'y', slot: 0 });
  addEdge(g, { from: 'b', to: 'y', slot: 1 });
  addOutput(g, 'y', 1);

  const run = computeRun(g);
  assert.equal(run.values.u, 9);
  assert.equal(run.values.a, 10);
  assert.equal(run.values.b, 18);
  assert.equal(run.values.y, 28);

  // y 反传：adj[a]=1, adj[b]=1。
  assert.equal(run.adjoints.a, 1);
  assert.equal(run.adjoints.b, 1);
  // a 向 u 贡献 1*1=1；b 向 u 贡献 1*2=2；u 的伴随必须跨节点累加为 3。
  // 逆拓扑序中 b 先于 a 被处理（Kahn 稳定序）：b 的贡献先到，a 加入时能看到累计值。
  const aStep = run.bsteps.find((s) => s.nodeId === 'a');
  const uContribFromA = aStep.contributions.find((c) => c.fromId === 'u');
  assert.equal(uContribFromA.add, 1);
  assert.equal(uContribFromA.priorAccumulated, 2, '处理 a 时 u 已收到 b 的 2，累加而非覆盖');
  assert.equal(uContribFromA.accumulated, 3);
  const bStep = run.bsteps.find((s) => s.nodeId === 'b');
  const uContribFromB = bStep.contributions.find((c) => c.fromId === 'u');
  assert.equal(uContribFromB.add, 2);
  assert.equal(run.adjoints.u, 3);
  // u=x²：dL/dx = 3 * 6 = 18。
  assert.equal(run.adjoints.x, 18);
});

test('双输出按用户权重做 VJP：L = 1·e^(x²) + 2·x³，x=1 → dL/dx = 2e+6', () => {
  const g = buildPreset('dual');
  const run = computeRun(g);
  assert.equal(run.seeds.find((s) => s.nodeId === 'p_dual_y1').weight, 1);
  assert.equal(run.seeds.find((s) => s.nodeId === 'p_dual_y2').weight, 2);
  assert.equal(run.adjoints.p_dual_y1, 1, '输出 1 的种子就是权重 1');
  assert.equal(run.adjoints.p_dual_y2, 2, '输出 2 的种子就是权重 2');
  approx(run.values.p_dual_y1, Math.E, 1e-12);
  assert.equal(run.values.p_dual_y2, 1);
  approx(run.L, Math.E + 2, 1e-12);
  // 路径：y1=e^s, s=x² → 对 x 贡献 1 * e * 2 = 2e；
  // y2=s·x=x³：经 s 的贡献 2*1*2=4 与直接到 x 的贡献 2*1=2，合计 6。
  approx(run.adjoints.p_dual_x, 2 * Math.E + 6, 1e-12);

  // 权重改成 0 / 换权重后种子与梯度随之改变（重新计算）。
  const g2 = buildPreset('dual');
  const out2 = g2.outputs.find((o) => o.id === 'p_dual_y2');
  out2.weight = 0;
  const run2 = computeRun(g2);
  approx(run2.adjoints.p_dual_x, 2 * Math.E, 1e-12);
});

test('max 等值点：报告不可导与左右分支，三种策略数值明确且不偷选', () => {
  const g = buildPreset('piecewise'); // x=0, c=0(常数), m=max(x,c)
  const avg = computeRun(g, { tiePolicy: 'average' });
  assert.equal(avg.values.p_pw_m, 0);
  assert.equal(avg.tieEvents.length, 1);
  const mStep = avg.bsteps.find((s) => s.nodeId === 'p_pw_m');
  assert.ok(mStep.tie, '反向步必须带折点双分支数据');
  assert.deepEqual(mStep.tie.left.grads, [1, 0]);
  assert.deepEqual(mStep.tie.right.grads, [0, 1]);
  // 左分支对 x 的贡献 g=1 → 1；对 c → 0；右分支相反。
  const leftX = mStep.tie.left.contributions.find((c) => c.fromId === 'p_pw_x');
  const rightX = mStep.tie.right.contributions.find((c) => c.fromId === 'p_pw_x');
  assert.equal(leftX.add, 1);
  assert.equal(rightX.add, 0);
  assert.equal(avg.adjoints.p_pw_x, 0.5, '默认中点策略显式取 0.5');
  assert.equal(avg.adjoints.p_pw_c, 0.5);

  const leftRun = computeRun(g, { tiePolicy: 'left' });
  assert.equal(leftRun.adjoints.p_pw_x, 1);
  assert.equal(leftRun.adjoints.p_pw_c, 0);
  const rightRun = computeRun(g, { tiePolicy: 'right' });
  assert.equal(rightRun.adjoints.p_pw_x, 0);
  assert.equal(rightRun.adjoints.p_pw_c, 1);

  // 非折点：x=1 时 max 取 x，导数 1；x=-1 时取常数 0，x 导数 0。
  setInputValue(g, 'p_pw_x', 1);
  const atOne = computeRun(g);
  assert.equal(atOne.adjoints.p_pw_x, 1);
  setInputValue(g, 'p_pw_x', -1);
  const atMinusOne = computeRun(g);
  assert.equal(atMinusOne.adjoints.p_pw_x, 0);
});

test('中心差分：可导点与 AD 一致；max 折点跳过而不是硬比', () => {
  // 共享样例 x=3：df/dx=12，中心差分应接近 12。
  const sampleRun = computeRun(buildSampleGraph());
  const dSample = diffCheckInput(sampleRun, 'x');
  assert.equal(dSample.status, 'ok');
  approx(dSample.cd, 12, 1e-8);
  assert.ok(Math.abs(dSample.err) < 1e-5);

  // 双输出 x=1：加权 VJP 与差分一致。
  const dualRun = computeRun(buildPreset('dual'));
  const dDual = diffCheckInput(dualRun, 'p_dual_x');
  assert.equal(dDual.status, 'ok');
  approx(dDual.cd, 2 * Math.E + 6, 1e-6);

  // ReLU 材料：x=1 / x=-1 可导且对照通过；x=0 折点必须 skip。
  const pw = buildPreset('piecewise');
  const pwRun0 = computeRun(pw);
  const d0 = diffCheckInput(pwRun0, 'p_pw_x');
  assert.equal(d0.status, 'skip');
  assert.match(d0.reason, /不可导|相等/);
  assert.equal(d0.cd, null);

  setInputValue(pw, 'p_pw_x', 1);
  const pwRun1 = computeRun(pw);
  const d1 = diffCheckInput(pwRun1, 'p_pw_x');
  assert.equal(d1.status, 'ok');
  approx(d1.cd, 1, 1e-6);

  setInputValue(pw, 'p_pw_x', -1);
  const pwRunM1 = computeRun(pw);
  const dM1 = diffCheckInput(pwRunM1, 'p_pw_x');
  assert.equal(dM1.status, 'ok');
  approx(dM1.cd, 0, 1e-6);

  // 批量差分默认跳过被标记为常数的 c=0。
  const rows = diffCheckAll(pwRun0);
  assert.deepEqual(rows.map((r) => r.inputId), ['p_pw_x']);
  const allRows = diffCheckAll(pwRun0, { includeConstants: true });
  assert.equal(allRows.length, 2);
});

test('中心差分直接验证平方与指数的局部导数', () => {
  const g = createGraph();
  const x = addNode(g, 'input', { id: 'x', value: 0.7 });
  const e = addNode(g, 'exp', { id: 'e' });
  addEdge(g, { from: 'x', to: 'e', slot: 0 });
  addOutput(g, 'e', 1);
  const run = computeRun(g);
  const d = centralDifference(g, 'x');
  approx(d.cd, Math.exp(0.7), 1e-7);
  const check = diffCheckInput(run, 'x');
  assert.equal(check.status, 'ok');
});

test('DAG 保护：自连与成环连线被拒绝', () => {
  const g = createGraph();
  const x = addNode(g, 'input', { id: 'x' });
  const a = addNode(g, 'add', { id: 'a' });
  const b = addNode(g, 'mul', { id: 'b' });
  addEdge(g, { from: 'x', to: 'a', slot: 0 });
  addEdge(g, { from: 'a', to: 'b', slot: 0 });
  assert.throws(() => addEdge(g, { from: 'b', to: 'a', slot: 1 }), /环/);
  assert.throws(() => addEdge(g, { from: 'a', to: 'a', slot: 0 }), /自身|环/);
  assert.deepEqual(topoOrder(g), ['x', 'a', 'b']);
});

test('Studio：反传暂停后改版，旧带在暂停处失效并保留快照，新版正确', () => {
  const studio = new Studio(); // 默认载入 shared 材料并生成 run #1
  const first = studio.activeRun;
  assert.equal(first.seq, 1);
  assert.equal(first.graph.nodes.find((n) => n.id === 'p_shared_x').value, 3);
  // 模拟学生已播放到反向第 2 步（f、u 两步中的位置：bpos=2 即全部反传完成）。
  studio.pos = first.fsteps.length;
  studio.bpos = 2;
  assert.equal(studio.cursorOf(first).bpos, 2);

  const out = studio.changeInputValue('p_shared_x', 4);
  const oldRun = out.previous;
  const newRun = out.run;

  // 旧运行被标记失效，失效边界记录为反传第 2 步之后。
  assert.equal(oldRun.id, first.id);
  assert.equal(oldRun.superseded, true);
  assert.equal(oldRun.supersededBy, newRun.id);
  assert.deepEqual(oldRun.invalidAt, { phase: 'backward', at: 2 });
  // 旧快照不可变：旧图里 x 仍是 3，旧结果仍是 f=18、df/dx=12。
  assert.equal(oldRun.graph.nodes.find((n) => n.id === 'p_shared_x').value, 3);
  assert.equal(oldRun.values.p_shared_f, 18);
  assert.equal(oldRun.adjoints.p_shared_x, 12);

  // 新版基于 x=4：u=16, f=32, df/dx = 2 * (2*4) = 16。
  assert.equal(newRun.seq, 2);
  assert.equal(newRun.graph.nodes.find((n) => n.id === 'p_shared_x').value, 4);
  assert.equal(newRun.values.p_shared_u, 16);
  assert.equal(newRun.values.p_shared_f, 32);
  assert.equal(newRun.adjoints.p_shared_x, 16);
  assert.equal(studio.activeRunId, newRun.id);
  assert.equal(studio.pos, 0);
  assert.equal(studio.bpos, 0);
  // 历史中两次运行都在。
  assert.equal(studio.runs.length, 2);

  // 失效上限：旧带反向只能揭示到第 2 步（与暂停点一致）。
  const cap = studio.invalidCap(oldRun);
  assert.equal(cap.b, 2);
  assert.equal(cap.f, oldRun.fsteps.length);
});

test('Studio：暂停在反传中途改连线同样失效，且新增边被新图采用', () => {
  const studio = new Studio();
  const old = studio.activeRun;
  studio.pos = old.fsteps.length;
  studio.bpos = 1; // 只走完第一个反向步（f）
  // 给 shared 图再加一个输出权重并改权重？这里测试连线：新增一个 square 链并连到 f?
  // 简化：把 f 的 slot1 的边从 u 改接为 x（会形成 x->u->f 与 x->f，仍是 DAG）。
  const edgeToReplace = old.graph.edges.find((e) => e.to === 'p_shared_f' && e.slot === 1);
  // 注意：studio 工作图与 old.graph 是不同快照；在工作图上找对应边。
  const workingEdge = studio.graph.edges.find((e) => e.to === 'p_shared_f' && e.slot === 1);
  assert.ok(workingEdge);
  const { connection } = studio.connect('p_shared_x', 'p_shared_f', 1);
  assert.ok(connection.replaced, '同槽位应替换旧边 u→f(slot1)');
  assert.equal(connection.replaced.id, workingEdge.id);
  assert.equal(connection.edge.from, 'p_shared_x');
  assert.equal(connection.edge.to, 'p_shared_f');
  assert.equal(connection.edge.slot, 1);
  const newRun = studio.activeRun;
  assert.equal(old.superseded, true);
  assert.deepEqual(old.invalidAt, { phase: 'backward', at: 1 });
  assert.ok(newRun.graph.edges.some((e) => e.from === 'p_shared_x' && e.to === 'p_shared_f' && e.slot === 1));
  // 新图 f = u + x = 9 + 3 = 12（x 未改）；反传累加结构变化。
  assert.equal(newRun.values.p_shared_f, 12);
});

test('Studio：纯布局移动不产生新版本', () => {
  const studio = new Studio();
  const before = studio.runs.length;
  studio.moveNodeLayout('p_shared_x', 123, 456);
  assert.equal(studio.runs.length, before);
  assert.equal(studio.graph.nodes.find((n) => n.id === 'p_shared_x').x, 123);
});

test('序列化/恢复：图与各次运行版本（含轨迹）完整往返', () => {
  const studio = new Studio();
  studio.pos = studio.activeRun.fsteps.length;
  studio.bpos = 1;
  studio.changeInputValue('p_shared_x', 5);
  studio.setTiePolicy('left'); // 对 shared 图无 max，但策略持久化
  const json = JSON.stringify(studio.serialize());
  const restored = Studio.fromJSON(JSON.parse(json));
  assert.equal(restored.runs.length, studio.runs.length);
  assert.equal(restored.graph.nodes.length, studio.graph.nodes.length);
  assert.equal(restored.graph.nodes.find((n) => n.id === 'p_shared_x').value, 5);
  assert.equal(restored.tiePolicy, 'left');
  // 各次运行的轨迹与关键数值都恢复。
  for (const r of studio.runs) {
    const rr = restored.runs.find((x) => x.id === r.id);
    assert.ok(rr);
    assert.equal(rr.fsteps.length, r.fsteps.length);
    assert.equal(rr.bsteps.length, r.bsteps.length);
    assert.deepEqual(rr.adjoints, r.adjoints);
    assert.equal(rr.superseded, r.superseded);
    assert.deepEqual(rr.invalidAt, r.invalidAt);
  }
  // 恢复后仍可继续改版，版本号递增。
  const n = restored.runs.length;
  restored.changeInputValue('p_shared_x', 6);
  assert.equal(restored.runs.length, n + 1);
  assert.equal(restored.activeRun.adjoints.p_shared_x, 2 * (2 * 6)); // f=u+u 双倍累加
});

test('三份内置材料都能完整计算且参考值成立', () => {
  for (const preset of PRESETS) {
    const run = computeRun(buildPreset(preset.id));
    assert.equal(run.errors.length, 0, `${preset.id} 不应有定义域错误`);
    assert.ok(run.fsteps.length >= 3);
    assert.equal(run.bsteps.length, run.fsteps.length);
    for (const row of diffCheckAll(run, { includeConstants: true })) {
      if (row.status === 'ok') {
        assert.ok(row.err <= row.tol * 10 + 1e-6, `${preset.id}/${row.tag} 差分超差: ${fmt(row.err)}`);
      } else {
        assert.equal(row.status, 'skip');
      }
    }
  }
  const shared = computeRun(buildPreset('shared'));
  assert.equal(shared.L, 18);
  assert.equal(shared.adjoints.p_shared_x, 12);
  const dual = computeRun(buildPreset('dual'));
  approx(dual.adjoints.p_dual_x, 2 * Math.E + 6, 1e-12);
  const pw = computeRun(buildPreset('piecewise'));
  assert.equal(pw.tieEvents.length, 1);
  assert.equal(pw.adjoints.p_pw_x, 0.5);
});
