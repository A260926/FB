#!/usr/bin/env node
'use strict';
/*
 * 离线布光练习台 —— 领域模型测试（无第三方依赖）
 * 运行：node test/model.test.js   （或 npm test）
 *
 * 覆盖任务要求的三项重点：
 *   1) 两路等亮时的合成结果（线性相加 -> +1 档），并与 fixtures/sample.json 公开值对齐；
 *   2) 快门补偿（快门只改变环境光，1/3 档坐标精确）；
 *   3) 多次往返调节（整数坐标 + 直接求幂，无累积舍入偏差）。
 * 另外覆盖锁定 + 自动补偿不得改动被锁定参数。
 */
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const B = require('../js/model.js');

let passed = 0;
let failed = 0;
const failures = [];

function test(name, fn) {
  try {
    fn();
    passed += 1;
    console.log('  PASS  ' + name);
  } catch (err) {
    failed += 1;
    failures.push({ name, err });
    console.error('  FAIL  ' + name + '\n        ' + (err && err.message ? err.message : err));
  }
}

console.log('\n[1] 公开样例 fixtures/sample.json 对齐');
const samplePath = path.join(__dirname, '..', 'fixtures', 'sample.json');
const sample = JSON.parse(fs.readFileSync(samplePath, 'utf8'));
console.log('    sample = ' + JSON.stringify(sample));

test('样例字段完整', () => {
  assert.equal(typeof sample.ambientLinear, 'number');
  assert.equal(typeof sample.flashLinear, 'number');
  assert.equal(typeof sample.shutterStops, 'number');
  assert.equal(typeof sample.expectedCombinedLinear, 'number');
});

test('等亮两路：1 + 1 = 2 线性，合成档差 +1', () => {
  const combined = B.combineLinear(sample.ambientLinear, sample.flashLinear);
  assert.equal(combined, 2);
  assert.ok(Math.abs(B.stopsOfLinear(combined) - 1) < 1e-12);
});

test('快门 -1 档只作用环境光：1 * 2^-1 = 0.5', () => {
  const ambientAfter = B.applyStops(sample.ambientLinear, sample.shutterStops);
  assert.ok(Math.abs(ambientAfter - 0.5) < 1e-12, 'ambient=' + ambientAfter);
  // 闪光分量不经过快门，保持 1
  assert.equal(sample.flashLinear, 1);
});

test('线性域相加后与 expectedCombinedLinear=1.5 一致', () => {
  const ambientAfter = B.applyStops(sample.ambientLinear, sample.shutterStops);
  const combined = B.combineLinear(ambientAfter, sample.flashLinear);
  assert.ok(Math.abs(combined - sample.expectedCombinedLinear) < 1e-12,
    'combined=' + combined + ' expected=' + sample.expectedCombinedLinear);
});

console.log('\n[2] 逆光人像范例与分量规则');
const preset = B.BACKLIT_PORTRAIT;
const ev0 = B.evaluate(preset.state, preset.meter);

test('逆光预设两路均在测光基准（dA3=dF3=0，线性=1）', () => {
  assert.equal(ev0.dA3, 0);
  assert.equal(ev0.dF3, 0);
  assert.equal(ev0.ambientLinear, 1);
  assert.equal(ev0.flashLinear, 1);
  assert.equal(ev0.combinedLinear, 2);
  assert.ok(Math.abs(ev0.combinedStops - 1) < 1e-12);
});

test('快门加快 1 档（s 18->21，仍在 1/200 同步内）复现样例 1.5', () => {
  const st = B.clampState(Object.assign({}, preset.state, { shutterS: preset.state.shutterS + 3 }), preset.meter);
  assert.equal(st.shutterS, 21);
  const ev = B.evaluate(st, preset.meter);
  assert.equal(ev.dA3, -3);          // 环境光 -1 档
  assert.equal(ev.dF3, 0);           // 闪光完全不受快门影响
  assert.ok(Math.abs(ev.ambientLinear - 0.5) < 1e-12);
  assert.equal(ev.flashLinear, 1);
  assert.ok(Math.abs(ev.combinedLinear - 1.5) < 1e-12);
  assert.ok(Math.abs(ev.combinedStops - Math.log2(1.5)) < 1e-12);
});

test('快门慢 1 档（s 18->15）环境光 +1 档、闪光不变', () => {
  const st = Object.assign({}, preset.state, { shutterS: preset.state.shutterS - 3 });
  const ev = B.evaluate(st, preset.meter);
  assert.equal(ev.dA3, 3);
  assert.equal(ev.dF3, 0);
  assert.ok(Math.abs(ev.ambientLinear - 2) < 1e-12);
  assert.equal(ev.flashLinear, 1);
  assert.ok(Math.abs(ev.combinedLinear - 3) < 1e-12);
});

test('光圈 / ISO / ND 同时作用两路，闪光功率只作用闪光', () => {
  const base = preset.state;
  const aperture = B.evaluate(Object.assign({}, base, { apertureA: base.apertureA - 3 }), preset.meter);
  assert.equal(aperture.dA3, 3); assert.equal(aperture.dF3, 3);

  const iso = B.evaluate(Object.assign({}, base, { isoI: 3 }), preset.meter);
  assert.equal(iso.dA3, 3); assert.equal(iso.dF3, 3);

  const nd = B.evaluate(Object.assign({}, base, { ndD: 3 }), preset.meter);
  assert.equal(nd.dA3, -3); assert.equal(nd.dF3, -3);

  const power = B.evaluate(Object.assign({}, base, { flashP: base.flashP + 3 }), preset.meter);
  assert.equal(power.dA3, 0); assert.equal(power.dF3, -3);
});

test('合成档差是 log2(线性和)，不是档数相加', () => {
  const ev = B.evaluate(Object.assign({}, preset.state, { flashP: 2 }), preset.meter);
  const expectedC = 1 + Math.pow(2, 1 / 3);
  assert.ok(Math.abs(ev.combinedLinear - expectedC) < 1e-12);
  assert.ok(Math.abs(ev.combinedStops - Math.log2(expectedC)) < 1e-12);
  // 若错误地把分量档差相加会得到 0 + 1/3 ≈ 0.333，与真实合成档差明显不同
  assert.ok(Math.abs(ev.combinedStops - (0 + 1 / 3)) > 0.5);
});

console.log('\n[3] 多次往返调节无累积偏差');

function hashState(s) {
  return B.PARAM_KEYS.map((k) => s[k]).join(',');
}

test('固定路径 200 轮往返后坐标与求值逐位一致', () => {
  const start = Object.assign({}, preset.state);
  const cur = Object.assign({}, start);
  const path = [
    ['shutterS', 2], ['apertureA', 1], ['isoI', 1], ['ndD', 1], ['flashP', 2],
    ['shutterS', -1], ['apertureA', -2], ['isoI', 2], ['ndD', -1], ['flashP', -1]
  ];
  const apply = (key, delta) => {
    const [lo, hi] = B.rangeOf(key, preset.meter);
    cur[key] = B.clampInt(cur[key] + delta, lo, hi);
  };
  for (let cycle = 0; cycle < 200; cycle++) {
    for (const [k, d] of path) apply(k, d);
    for (let i = path.length - 1; i >= 0; i--) apply(path[i][0], -path[i][1]);
  }
  assert.equal(hashState(cur), hashState(start));
  const a = B.evaluate(start, preset.meter);
  const b = B.evaluate(cur, preset.meter);
  assert.equal(b.ambientLinear, a.ambientLinear);
  assert.equal(b.flashLinear, a.flashLinear);
  assert.equal(b.combinedLinear, a.combinedLinear);
  assert.equal(b.combinedStops, a.combinedStops);
});

test('伪随机滑杆往返 500 步（按实际钳制增量撤回）后回到起点且输出相同', () => {
  let seed = 20261206;
  const rnd = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296; };
  const start = Object.assign({}, preset.state);
  const cur = Object.assign({}, start);
  const applied = []; // 记录每次实际生效的增量（边界钳制后），保证逆操作严格可撤回
  for (let i = 0; i < 500; i++) {
    const key = B.PARAM_KEYS[Math.floor(rnd() * B.PARAM_KEYS.length)];
    const dir = rnd() < 0.5 ? -1 : 1;
    const [lo, hi] = B.rangeOf(key, preset.meter);
    const next = B.clampInt(cur[key] + dir, lo, hi);
    applied.push([key, next - cur[key]]);
    cur[key] = next;
  }
  for (let i = applied.length - 1; i >= 0; i--) {
    const [key, realDelta] = applied[i];
    const [lo, hi] = B.rangeOf(key, preset.meter);
    cur[key] = B.clampInt(cur[key] - realDelta, lo, hi);
  }
  assert.deepEqual(cur, start, '往返后状态应与起点完全一致');
  const ev1 = B.evaluate(start, preset.meter);
  const ev2 = B.evaluate(cur, preset.meter);
  assert.equal(ev2.ambientLinear, ev1.ambientLinear);
  assert.equal(ev2.flashLinear, ev1.flashLinear);
  assert.equal(ev2.combinedLinear, ev1.combinedLinear);
});

test('三分之一档直接求幂与“逐档累乘”路线无关（模型不递推）', () => {
  // d3=6 即 2 整档：直接 Math.pow(2, 6/3) 必须精确等于 4
  assert.equal(B.pow2Third(6), 4);
  assert.equal(B.pow2Third(3), 2);
  assert.equal(B.pow2Third(0), 1);
  // 连续调用同一整数坐标结果位相同
  const x1 = B.pow2Third(7);
  for (let i = 0; i < 1000; i++) B.pow2Third(7);
  assert.equal(B.pow2Third(7), x1);
});

console.log('\n[4] 锁定与自动补偿');
const demo2 = B.clampState(
  Object.assign({}, preset.state, { shutterS: preset.state.shutterS + 3 }),
  preset.meter
);
const targetC = B.evaluate(preset.state, preset.meter).combinedLinear;

test('锁定光圈后，用闪光功率补偿：只改 flashP，锁定项不变', () => {
  const plan = B.planCompensation({
    state: demo2, meter: preset.meter, lever: 'flashP',
    targetLinear: targetC, locks: { apertureA: true }
  });
  assert.ok(plan.ok, plan.reason);
  assert.equal(plan.lever, 'flashP');
  assert.equal(plan.nextState.apertureA, demo2.apertureA);
  assert.equal(plan.nextState.shutterS, demo2.shutterS);
  assert.equal(plan.lockedKeys[0], 'apertureA');
  assert.deepEqual(plan.freeKeys, ['shutterS', 'isoI', 'ndD', 'flashP']);
  assert.ok(Math.abs(plan.residualStops) < 0.1, 'residual=' + plan.residualStops);
  // 补偿确实把 C 从 1.5 拉向目标 2
  assert.ok(plan.after.combinedLinear > 1.8, 'C_after=' + plan.after.combinedLinear);
});

test('指定已锁定杠杆时规划被拒绝', () => {
  const plan = B.planCompensation({
    state: demo2, meter: preset.meter, lever: 'apertureA',
    targetLinear: targetC, locks: { apertureA: true }
  });
  assert.equal(plan.ok, false);
  assert.equal(plan.reason, 'LEVER_LOCKED');
});

test('auto 补偿在多种锁定组合下绝不修改锁定键', () => {
  const patterns = [
    {}, { shutterS: true }, { apertureA: true }, { isoI: true },
    { ndD: true }, { flashP: true }, { shutterS: true, apertureA: true },
    { isoI: true, ndD: true, flashP: true }, { shutterS: true, apertureA: true, isoI: true, ndD: true, flashP: true }
  ];
  for (const locks of patterns) {
    const plan = B.planCompensation({ state: demo2, meter: preset.meter, lever: 'auto', targetLinear: targetC, locks });
    if (B.freeKeysOf(locks).length === 0) {
      assert.equal(plan.ok, false, '全锁定时应无自由杠杆');
      continue;
    }
    assert.ok(plan.ok, 'locks=' + JSON.stringify(locks) + ' reason=' + plan.reason);
    for (const k of B.PARAM_KEYS) {
      if (locks[k]) assert.equal(plan.nextState[k], demo2[k], '锁定键 ' + k + ' 被改动');
    }
  }
});

test('补偿网格就近原则：目标不可精确命中时报告残差而不是伪造精确', () => {
  // demo2 C=1.5，锁光圈，杠杆 flashP；目标 2 在 p 网格上只能就近
  const plan = B.planCompensation({
    state: demo2, meter: preset.meter, lever: 'flashP',
    targetLinear: 2, locks: { apertureA: true }
  });
  assert.ok(plan.residualAbsStops > 1e-9, '应存在网格残差，实际 ' + plan.residualAbsStops);
  assert.ok(plan.residualAbsStops < 0.1, '就近残差应小于 0.1 档，实际 ' + plan.residualAbsStops);
});

console.log('\n[5] 浏览器/页面共用的 runSelfTests 全绿');
const self = B.runSelfTests();
let selfFail = 0;
for (const r of self) {
  if (!r.pass) { selfFail += 1; console.error('  SELF-FAIL ' + r.name + ' :: ' + r.detail); }
}
assert.equal(selfFail, 0, 'runSelfTests 有 ' + selfFail + ' 项失败');
console.log('    runSelfTests: ' + self.length + ' 项全部通过');

console.log('\n========================================');
console.log('测试结果：' + passed + ' 通过 / ' + failed + ' 失败');
if (failed > 0) {
  console.error('失败项：');
  for (const f of failures) console.error(' - ' + f.name + ': ' + f.err.message);
  process.exit(1);
}
console.log('ALL_TESTS_PASS');
