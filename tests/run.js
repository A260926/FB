#!/usr/bin/env node
/*!
 * 核心测试入口（无第三方依赖）：node tests/run.js
 * 同时读取 fixtures/sample.json，校验它与核心约定一致。
 */
const fs = require('node:fs');
const path = require('node:path');
const Core = require('../js/core.js');
const Cases = require('./cases.js');

function makeCheck() {
  return {
    eq(actual, expected, msg) {
      if (!Object.is(actual, expected)) {
        throw new Error((msg || 'eq') + ' | expected=' + JSON.stringify(expected) + ' actual=' + JSON.stringify(actual));
      }
    },
    approx(actual, expected, eps, msg) {
      const e = typeof eps === 'number' ? eps : 1e-6;
      if (typeof actual !== 'number' || typeof expected !== 'number' || Math.abs(actual - expected) > e) {
        throw new Error((msg || 'approx') + ' | expected≈' + expected + '±' + e + ' actual=' + actual);
      }
    },
    ok(value, msg) {
      if (!value) throw new Error(msg || 'expected truthy value');
    },
    deepEq(actual, expected, msg) {
      const a = JSON.stringify(actual);
      const b = JSON.stringify(expected);
      if (a !== b) throw new Error((msg || 'deepEq') + ' | expected=' + b + ' actual=' + a);
    }
  };
}

// 与公开 fixture 的一致性检查
const samplePath = path.join(__dirname, '..', 'fixtures', 'sample.json');
const sample = JSON.parse(fs.readFileSync(samplePath, 'utf8'));
const check = makeCheck();
check.eq(sample.noGoHalfAngleDeg, Core.DEFAULT_PARAMS.noGoHalfAngleDeg, '默认禁航半角应与 fixture 一致');
check.eq(sample.tackPenaltySeconds, Core.DEFAULT_PARAMS.tackPenaltySeconds, '默认换舷损失应与 fixture 一致');
{
  const u = Core.headingVector(sample.relativeHeadingDeg);
  const leg = Core.evaluateLeg({ x: 0, y: 0 }, { x: 100 * u.x, y: 100 * u.y },
    { windFromDeg: 0, noGoHalfAngleDeg: sample.noGoHalfAngleDeg, table: Core.DEFAULT_TABLE }, null);
  check.eq(leg.legal, false, 'fixture 相对角 20° 必须判 invalid-upwind-segment');
  check.ok(leg.reasons.some((p) => p.includes('in-no-go-zone')), 'fixture 期望类别 invalid-upwind-segment');
  console.log('FIXTURE_OK fixtures/sample.json -> ' + sample.expected);
}

const cases = Cases.buildCases(Core);
let pass = 0;
let fail = 0;
const failures = [];
const started = Date.now();

for (const tc of cases) {
  try {
    tc.run(makeCheck());
    pass += 1;
    console.log('PASS  ' + tc.name);
  } catch (err) {
    fail += 1;
    failures.push({ name: tc.name, error: err });
    console.log('FAIL  ' + tc.name);
    console.log('      ' + (err && err.message ? err.message : String(err)));
  }
}

console.log('');
console.log('核心测试：' + pass + ' 通过 / ' + fail + ' 失败（' + (Date.now() - started) + ' ms，共 ' + cases.length + ' 组）');
if (fail > 0) {
  process.exitCode = 1;
} else {
  console.log('ALL_CORE_TESTS_PASS');
}
