import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { CASES } from '../src/cases.mjs';
import { createSession, runAuto } from '../src/solver.mjs';
import { verifyHistoryTree } from '../src/verify.mjs';
import { F } from '../src/fraction.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.join(here, '..');

function runCase(c) {
  const session = createSession(c.input);
  const { outcome, path } = runAuto(session);
  const errors = verifyHistoryTree(session);
  return { session, outcome, path, errors };
}

for (const c of CASES) {
  test(`案例 ${c.id}（${c.title}）：自动 Bland 全程等式关系与原问题映射校验`, () => {
    const { outcome, path, errors } = runCase(c);
    assert.deepEqual(errors, [], `每步校验错误:\n${errors.join('\n')}`);
    assert.equal(outcome.kind, c.expected.outcome, `终止类型应为 ${c.expected.outcome}，实际 ${outcome.kind}`);

    if (c.expected.outcome === 'optimal') {
      const sol = outcome.solution;
      assert.equal(sol.z, c.expected.z, `最优值应为 ${c.expected.z}，实际 ${sol.z}`);
      assert.deepEqual(sol.x, c.expected.x, `决策解应为 ${JSON.stringify(c.expected.x)}，实际 ${JSON.stringify(sol.x)}`);
      assert.ok(sol.objectiveMatches, 'c·x 必须等于表中 z');
      assert.ok(sol.allConstraintsSatisfied, '最优解必须逐条满足原始约束');
      assert.ok(sol.allXNonNegative, '决策变量非负');
      // 每个枢轴边都应记录基身份变化
      const pivots = path.filter((n) => n.action?.type === 'pivot');
      for (const n of pivots) {
        assert.ok(n.action.enteringName && n.action.leavingName);
        assert.equal(n.tableau.basis[n.action.row], n.tableau.vars[n.action.col].col,
          '枢轴后 pivot 行的基必须是入基列（基身份保留）');
      }
    }

    if (c.expected.outcome === 'infeasible') {
      const cert = outcome.certificate;
      assert.equal(cert.wstar, c.expected.wstar);
      assert.ok(cert.allNonPositive, '证书要求结构系数全 ≤ 0');
      assert.ok(F.from(cert.wstar).isPos());
      // 证书 λ 组合可代回：至少存在一组原始约束来源
      assert.ok(cert.lambdaLines.length >= 1);
    }

    if (c.expected.outcome === 'unbounded') {
      const cert = outcome.certificate;
      assert.deepEqual(cert.dXText, c.expected.rayDX, '射线原决策方向不符');
      assert.equal(cert.rate, c.expected.rate, '目标沿射线变化率不符');
      for (const k of cert.constraintChecks) assert.ok(k.at0, `射线起点应满足约束 ${k.index + 1}`);
    }

    if (c.expected.removedRows) {
      const removals = path.filter((n) => n.action?.type === 'remove-row');
      assert.equal(removals.length, c.expected.removedRows);
      const act = removals[0].action;
      assert.ok(act.cert.structuralZero && act.cert.rhsZero, '删行证书必须证明组合为零行');
    }

    if (c.expected.expelPivots) {
      const expels = path.filter((n) => n.action?.via === 'expel-auto' || n.action?.via === 'expel-manual');
      assert.equal(expels.length, c.expected.expelPivots, '应发生规定次数的人工驱逐换基');
      assert.ok(expels.every((n) => n.action.specialExpel === true));
    }

    if (c.expected.minDegeneratePivots) {
      const deg = path.filter((n) => n.action?.degenerate);
      assert.ok(deg.length >= c.expected.minDegeneratePivots, `应至少 ${c.expected.minDegeneratePivots} 个退化枢轴`);
    }
  });
}

test('公开 fixtures/sample.json（x≥2 与 x≤1）被引擎判定不可行且证书通过', async () => {
  const raw = JSON.parse(await readFile(path.join(repoRoot, 'fixtures', 'sample.json'), 'utf8'));
  const session = createSession(raw);
  const { outcome } = runAuto(session);
  assert.equal(outcome.kind, 'infeasible');
  assert.equal(outcome.certificate.wstar, '1');
  assert.deepEqual(verifyHistoryTree(session), []);
  // 直白矛盾映射
  const texts = outcome.certificate.mapping.map((m) => m.meaning).join(' ');
  assert.ok(texts.includes('≥ 0'));
});

test('Bland 规则在退化案例上确定性终止且不产生重复表', () => {
  const c = CASES.find((x) => x.id === 'degenerate_bland');
  const { session, path } = runCase(c);
  const sigs = new Set();
  for (const n of path) {
    // 完整表签名（含目标行与阶段），跨阶段的同基表不算循环
    const sig = n.stage + '|' + n.tableau.basis.join(',') + '|'
      + n.tableau.rows.map((r) => r.map((f) => f.toString()).join(',')).join(';')
      + '|' + n.tableau.obj.map((f) => f.toString()).join(',');
    assert.ok(!sigs.has(sig), '历史路径中出现完全相同的表签名，可能循环');
    sigs.add(sig);
  }
  // 自动演示全程使用 Bland/规定收尾
  assert.ok(path.every((n) => !n.action || ['bland', 'expel-auto', 'init-phase1', 'phase2-restore'].includes(n.action.via ?? n.action.type)));
});

test('八变量十二约束规模的案例可完成且校验通过', () => {
  const input = {
    sense: 'max',
    c: ['1', '2', '3', '4', '5', '6', '7', '8'],
    constraints: Array.from({ length: 12 }, (_, i) => ({
      a: Array.from({ length: 8 }, (_, j) => String(((i + j) % 5) - 2)),
      op: i % 4 === 0 ? '>=' : i % 4 === 1 ? '=' : '<=',
      b: String(2 + (i % 4)),
    })),
  };
  const session = createSession(input);
  const { outcome } = runAuto(session, session.rootId, 600);
  assert.ok(['optimal', 'infeasible', 'unbounded'].includes(outcome.kind));
  assert.deepEqual(verifyHistoryTree(session), []);
});

test('最小化方向：min z=x1+x2，x1+x2≥2 得 z*=2 且代回通过', () => {
  const input = {
    sense: 'min',
    c: ['1', '1'],
    constraints: [
      { a: ['1', '1'], op: '>=', b: '2' },
      { a: ['1', '0'], op: '<=', b: '3' },
      { a: ['0', '1'], op: '<=', b: '3' },
    ],
  };
  const session = createSession(input);
  const { outcome } = runAuto(session);
  assert.equal(outcome.kind, 'optimal');
  assert.equal(outcome.solution.z, '2');
  assert.ok(outcome.solution.objectiveMatches);
  assert.ok(outcome.solution.allConstraintsSatisfied);
  assert.deepEqual(verifyHistoryTree(session), []);
});

test('最小化无界：min z=-x1（x2 系数 0）沿 (1,1) 射线 z→−∞，射线代回成立', () => {
  const input = {
    sense: 'min',
    c: ['-1', '0'],
    constraints: [{ a: ['1', '-1'], op: '<=', b: '1' }],
  };
  const session = createSession(input);
  const { outcome } = runAuto(session);
  assert.equal(outcome.kind, 'unbounded');
  const cert = outcome.certificate;
  assert.deepEqual(cert.dXText, ['1', '1']);
  assert.equal(cert.rate, '-1');
  assert.ok(cert.conclusion.includes('−∞'));
  assert.deepEqual(verifyHistoryTree(session), []);
});