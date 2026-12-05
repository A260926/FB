'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const { runAll } = require('../scripts/verify-scenarios.js');

test('随仓库附带的场景脚本（边界/捕获/迟到按键/双阶梯/暂停）全部断言通过', () => {
  const { results } = runAll();
  const failed = results.filter((r) => !r.ok);
  assert.equal(results.length, 5, '应包含 5 个场景');
  assert.deepEqual(failed.map((r) => r.name + ': ' + r.error), []);
});
