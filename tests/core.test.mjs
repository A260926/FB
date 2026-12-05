// core.test.mjs —— 领域核心测试：闭包、模晶格相等、轨道分合、校验、工程往返、历史。
// 运行：npm test （node --test tests/）
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

import { CORE_CHECKS, runCoreSelfTests } from '../src/selftest.js';
import { History } from '../src/history.js';
import {
  buildGroup, computeOrbit, parseProject, serializeProject, PRESETS,
  parseRat, R, pointsEqualMod, rat,
} from '../src/cryst-core.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const sample = JSON.parse(readFileSync(path.join(here, '..', 'fixtures', 'sample.json'), 'utf8'));

// 让 selftest 中的样例检查直接使用仓库夹具
globalThis.__SAMPLE_FIXTURE__ = sample;

// 共享断言集合逐条注册为 node:test 用例（浏览器“核心自测”跑的是同一批检查）
for (const check of CORE_CHECKS) {
  test(check.name, async () => {
    await check.run();
  });
}

test('runCoreSelfTests 汇总全部通过', async () => {
  const report = await runCoreSelfTests();
  assert.equal(report.failed, 0, report.results.filter((r) => !r.ok).map((r) => `${r.name}: ${r.error}`).join('\n'));
  assert.equal(report.passed, report.total);
});

test('公开夹具 sample.json 端到端：闭包→轨道→参考重数', () => {
  const group = buildGroup(sample.operations);
  assert.ok(group.ok, JSON.stringify(group.errors));
  assert.equal(group.group.length, 2);
  const orbit = computeOrbit(group.group, sample.position);
  assert.ok(orbit.ok);
  assert.equal(orbit.multiplicity, sample.expectedOrbitSize);
  assert.equal(orbit.stabilizerSize, 2);
  // 每个位置的产生操作可追溯
  const home = orbit.homePoint;
  assert.ok(home.producers.some((p) => p.word === 'g1'));
  assert.ok(home.producers.some((p) => p.word === 'I'));
});

test('模晶格相等：精确有理数，不被浮点接近欺骗', () => {
  const a = parseRat('1/3').value;
  const b = parseRat('4/3').value;
  assert.ok(!parseRat('0.3333333333333333').ok, '超长十进制约分后分母超过 12，输入层拒绝');
  assert.ok(pointsEqualMod([a, R.zero(), R.zero()], [b, R.zero(), R.zero()]));
  const near = rat(3333333333333333n, 10000000000000000n); // 0.3333333333333333 的精确值
  assert.ok(!pointsEqualMod([rat(1n, 3n), R.zero(), R.zero()], [near, R.zero(), R.zero()]),
    '1/3 与 0.3333333333333333 精确值不模相等');
  // 分母受限网格上的判定仍然精确
  assert.ok(pointsEqualMod([rat(1n, 12n), rat(11n, 12n), rat(0n)], [rat(13n, 12n), rat(-1n, 12n), rat(5n)]));
});

test('轨道分合序列（C2 样例群）在精确网格上可重复', () => {
  const group = buildGroup(PRESETS[1].doc.generators);
  const seq = [
    { p: ['1/12', '1/12', '1/3'], m: 2, s: 1 },
    { p: ['1/12', '0', '1/3'], m: 2, s: 1 },
    { p: ['0', '0', '1/3'], m: 1, s: 2 },
    { p: ['0', '1/12', '1/3'], m: 2, s: 1 },
    { p: ['11/12', '0', '1/3'], m: 2, s: 1 },
  ];
  for (const step of seq) {
    const o = computeOrbit(group.group, step.p);
    assert.equal(o.multiplicity, step.m, `位置 ${step.p} 重数`);
    assert.equal(o.stabilizerSize, step.s, `位置 ${step.p} 稳定子`);
    assert.ok(o.theoremOk);
  }
});

test('撤销/重做历史：离散提交与编辑基线', () => {
  const h = new History({ n: 0 });
  assert.equal(h.snapshot().canUndo, false);
  h.commit({ n: 1 });
  h.commit({ n: 2 });
  assert.equal(h.current.n, 2);
  assert.ok(h.snapshot().canUndo);
  assert.ok(h.undo());
  assert.equal(h.current.n, 1);
  assert.ok(h.undo());
  assert.equal(h.current.n, 0);
  assert.ok(h.redo());
  assert.equal(h.current.n, 1);
  // 新提交清空 redo 分支
  h.commit({ n: 9 });
  assert.equal(h.future.length, 0);
  assert.equal(h.redo(), false);
  // 文本编辑手势：begin/end 合并为一步
  const h2 = new History({ text: 'a' });
  h2.beginEdit();
  h2.current.text = 'ab'; // 直接改当前文档（模拟输入）
  h2.endEdit(h2.current);
  assert.equal(h2.past.length, 2); // 初始 + 编辑基线
  h2.undo();
  assert.equal(h2.current.text, 'a');
});

test('工程文件保存恢复来源操作文本', () => {
  const doc = PRESETS[2].doc; // 半晶格平移
  const text = serializeProject(doc);
  const restored = parseProject(text);
  assert.ok(restored.ok, restored.errors?.join('\n'));
  assert.equal(restored.doc.generators[0].cells.t[0], '1/2');
  const g1 = buildGroup(doc.generators);
  const g2 = buildGroup(restored.doc.generators);
  assert.equal(g1.group.length, g2.group.length);
  const o1 = computeOrbit(g1.group, doc.atom.position);
  const o2 = computeOrbit(g2.group, restored.doc.atom.position);
  assert.equal(o2.multiplicity, o1.multiplicity);
  assert.deepEqual(
    o2.points.map((p) => p.p.map((r) => `${r.n}/${r.d}`)),
    o1.points.map((p) => p.p.map((r) => `${r.n}/${r.d}`)),
  );
});

test('所有预设的保存文件都能重新解析', () => {
  for (const preset of PRESETS) {
    const text = serializeProject(preset.doc);
    const r = parseProject(text);
    assert.ok(r.ok, `${preset.id}: ${r.errors?.join(';')}`);
    assert.equal(r.doc.generators.length, preset.doc.generators.length);
  }
});
