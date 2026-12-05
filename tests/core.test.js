'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const Astro = require('../js/astro.js');
const { runChecks } = require('../js/checks.js');

// 页面“运行自测”按钮执行的同一套领域检查；在 Node 下作为测试断言。
test('共享检查套件全部通过（坐标往返 / 翻转一致 / 角度连续性 / 可达性）', () => {
  const report = runChecks(Astro);
  const failed = report.results.filter((r) => !r.pass);
  for (const r of failed) {
    console.error(`FAIL: ${r.name}\n  ${r.detail}`);
  }
  assert.equal(report.total, report.passed,
    `${failed.length}/${report.total} 项检查失败`);
  console.log(`\n领域检查 ${report.passed}/${report.total} 通过`);
  for (const r of report.results) {
    console.log(`${r.pass ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
  }
});

test('公开材料 fixture：sample.json 的参考值与实现一致', () => {
  const sample = require('../fixtures/sample.json');
  const out = Astro.equatorialToHorizontal({
    latitudeDeg: sample.latitudeDeg,
    lstDeg: 0,
    raDeg: 0,
    decDeg: sample.declinationDeg,
  });
  assert.ok(Math.abs(out.alt - sample.expectedAltitudeDeg) < 1e-9);
  assert.equal(sample.hourAngleDeg, 0);
});
