'use strict';
// Node 原生测试入口：`npm test` 或 `node --test tests/`
const test = require('node:test');
const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const path = require('node:path');
const { TEST_CASES } = require('./core-cases.js');

for (const c of TEST_CASES) {
  test(c.name, () => {
    c.fn();
  });
}

test('公开材料检查工具 tools/check-materials.mjs 通过', () => {
  const repoRoot = path.join(__dirname, '..');
  const out = execFileSync(process.execPath, ['tools/check-materials.mjs'], {
    cwd: repoRoot,
    encoding: 'utf8'
  });
  assert.match(out, /INPUT_MATERIAL_OK case_91a597ca/);
});
