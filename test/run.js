#!/usr/bin/env node
/* 零依赖测试入口：node test/run.js （或 npm test）。
 * 运行 js/scenarios.js 中与浏览器自检共用的全部场景，
 * 并核对仓库公开约定 fixtures/sample.json（priorities / swap / expectedParityFlip）。
 */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');

const C = require('../js/core.js');
const Scenarios = require('../js/scenarios.js');

let failures = 0;
let passes = 0;
const tStart = Date.now();

for (const sc of Scenarios.createScenarios(C)) {
  try {
    sc.fn();
    passes += 1;
    console.log('  PASS  ' + sc.name);
  } catch (e) {
    failures += 1;
    console.log('  FAIL  ' + sc.name);
    console.log('        ' + String(e && e.message ? e.message : e).split('\n').join('\n        '));
  }
}

/* ---- 公开 fixture 约定：priorities=[1,2,3,4]，swap=[1,2]，expectedParityFlip=true ---- */
try {
  const sample = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'fixtures', 'sample.json'), 'utf8'));
  assert.deepEqual(sample.priorities, [1, 2, 3, 4], 'sample.priorities 应为 [1,2,3,4]');
  assert.deepEqual(sample.swap, [1, 2], 'sample.swap 应为 [1,2]');
  assert.equal(sample.expectedParityFlip, true, 'sample.expectedParityFlip 应为 true');

  // 用核心几何复现该约定：四个优先级基团按 1..4 占据 TETRA 顶点；
  // 交换 swap 指定的两个位置（1 基索引）等价于一次奇置换，奇偶必须翻转。
  const T = C.TETRA;
  const labelBefore = C.chiralityFromPositions(T[0], T[1], T[2], T[3]).label;
  const pos = [T[0].slice(), T[1].slice(), T[2].slice(), T[3].slice()];
  const [a, b] = sample.swap.map((x) => x - 1);
  const tmp = pos[a]; pos[a] = pos[b]; pos[b] = tmp;
  const labelAfter = C.chiralityFromPositions(pos[0], pos[1], pos[2], pos[3]).label;
  assert.notEqual(labelBefore, labelAfter, 'sample 约定的 swap[1,2] 必须翻转奇偶');
  console.log('  PASS  13 公开 fixture fixtures/sample.json：swap[1,2] 使 ' + labelBefore + ' → ' + labelAfter +
    '（expectedParityFlip=true 与核心一致）');
  passes += 1;
} catch (e) {
  failures += 1;
  console.log('  FAIL  13 公开 fixture 核对');
  console.log('        ' + String(e && e.message ? e.message : e));
}

const ms = Date.now() - tStart;
console.log('\n----------------------------------------');
console.log('结果：' + passes + ' 通过，' + failures + ' 失败，用时 ' + ms + 'ms');
if (failures > 0) {
  console.log('TESTS_FAILED');
  process.exit(1);
}
console.log('ALL_TESTS_PASSED');
