import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { F } from '../src/fraction.mjs';
import { parseProblem, standardize, flipOp, MAX_VARS, MAX_CONSTRAINTS } from '../src/model.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.join(here, '..');

test('限制为八变量十二约束', () => {
  assert.equal(MAX_VARS, 8);
  assert.equal(MAX_CONSTRAINTS, 12);
  assert.throws(() => parseProblem({ sense: 'max', c: new Array(9).fill('1'), constraints: [{ a: ['1'], op: '<=', b: '1' }] }), /1\.\.8/);
  const many = { sense: 'max', c: ['1'], constraints: new Array(13).fill(0).map(() => ({ a: ['1'], op: '<=', b: '1' })) };
  assert.throws(() => parseProblem(many), /1\.\.12/);
  // 边界：8 变量 12 约束可解析
  const ok = parseProblem({
    sense: 'max',
    c: new Array(8).fill('1/2'),
    constraints: new Array(12).fill(0).map((_, i) => ({ a: new Array(8).fill(i % 2 ? '1' : '-1/2'), op: i % 3 ? '<=' : '>=', b: String(i + 1) })),
  });
  assert.equal(ok.n, 8);
  assert.equal(ok.m, 12);
});

test('输入系数支持字符串有理数并保留精确值', () => {
  const p = parseProblem({ sense: 'min', c: ['1/3', '-0.5'], constraints: [{ a: ['2/3', '0.25'], op: '=', b: '-1/2' }] });
  assert.equal(p.c[0].toString(), '1/3');
  assert.equal(p.c[1].toString(), '-1/2');
  assert.equal(p.constraints[0].a[0].toString(), '2/3');
  assert.equal(p.constraints[0].a[1].toString(), '1/4');
  assert.equal(p.constraints[0].b.toString(), '-1/2');
});

test('负右端标准化：整行变号且方向同时反转', () => {
  const std = standardize({
    sense: 'max', c: ['1'],
    constraints: [
      { a: ['-1'], op: '<=', b: '-2' },  // -x <= -2  → x >= 2
      { a: ['-1'], op: '>=', b: '-3' },  // -x >= -3  → x <= 3
      { a: ['1'], op: '=', b: '-4' },    // x = -4    → -x = 4（方向仍为 =）
      { a: ['1'], op: '<=', b: '0' },    // b=0 不反转
    ],
  });
  const [r0, r1, r2, r3] = std.rows;
  assert.equal(r0.flipped, true);
  assert.equal(r0.normOp, '>=');
  assert.equal(r0.normA[0].toString(), '1');
  assert.equal(r0.normB.toString(), '2');
  assert.equal(r0.added.kind, 'surplus');
  assert.equal(r0.added.coeff.toString(), '-1');
  assert.ok(r0.artCol !== null);
  assert.equal(std.vars[r0.baseCol].kind, 'artificial'); // 初始基是人工列而非剩余列

  assert.equal(r1.flipped, true);
  assert.equal(r1.normOp, '<=');
  assert.equal(r1.normA[0].toString(), '1');
  assert.equal(r1.normB.toString(), '3');
  assert.equal(r1.added.kind, 'slack');
  assert.equal(std.vars[r1.baseCol].kind, 'slack');

  assert.equal(r2.flipped, true);
  assert.equal(r2.normOp, '=');
  assert.equal(r2.normA[0].toString(), '-1');
  assert.equal(r2.normB.toString(), '4');
  assert.equal(r2.added, null);
  assert.equal(std.vars[r2.baseCol].kind, 'artificial');

  assert.equal(r3.flipped, false);
  assert.equal(r3.normOp, '<=');
  assert.equal(r3.normB.toString(), '0');
  assert.equal(std.vars[r3.baseCol].kind, 'slack');
});

test('flipOp 方向映射正确', () => {
  assert.equal(flipOp('<='), '>=');
  assert.equal(flipOp('>='), '<=');
  assert.equal(flipOp('='), '=');
});

test('列顺序：决策 → 松弛/剩余（按约束）→ 人工（按约束）', () => {
  const std = standardize({
    sense: 'max', c: ['1', '1'],
    constraints: [
      { a: ['1', '0'], op: '>=', b: '1' }, // 剩余 t1 + 人工 a1
      { a: ['0', '1'], op: '<=', b: '2' }, // 松弛 s2
      { a: ['1', '1'], op: '=', b: '3' },   // 人工 a3
    ],
  });
  assert.deepEqual(std.vars.map((v) => v.id), ['x1', 'x2', 't1', 's2', 'a1', 'a3']);
  assert.equal(std.V, 6);
  assert.equal(std.rows[0].baseCol, 4); // a1
  assert.equal(std.rows[1].baseCol, 3); // s2
  assert.equal(std.rows[2].baseCol, 5); // a3
  // 每行初始基列是单位向量
  for (const r of std.rows) {
    assert.equal(r.row[r.baseCol].eq(F.ONE), true);
    for (const other of std.rows) {
      if (other === r) continue;
      assert.ok(other.row[r.baseCol].isZero());
    }
  }
  // 标准化事件包含反转与人工说明
  assert.ok(std.events.some((e) => e.kind === 'artificial'));
});

test('公开 fixtures/sample.json 可解析且字段符合约定', async () => {
  const raw = JSON.parse(await readFile(path.join(repoRoot, 'fixtures', 'sample.json'), 'utf8'));
  assert.equal(raw.expected, 'infeasible');
  const p = parseProblem(raw); // 无 sense 时默认 max
  assert.equal(p.sense, 'max');
  assert.equal(p.n, 1);
  assert.equal(p.m, 2);
  const std = standardize(p);
  assert.equal(std.rows[0].normOp, '>=');
  assert.equal(std.rows[1].normOp, '<=');
});
