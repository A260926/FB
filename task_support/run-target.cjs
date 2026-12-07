'use strict';
// This launcher contains no connection-affinity implementation or target cases.
const fs = require('node:fs');
const {spawnSync} = require('node:child_process');
function run(file, requireCases) {
  if (!fs.existsSync(file) || fs.statSync(file).size === 0) {
    throw new Error(`${file} must exist and contain target tests`);
  }
  const result = spawnSync(process.execPath, ['--test', '--test-reporter=tap', file], {
    encoding: 'utf8', maxBuffer: 16 * 1024 * 1024, timeout: 90000
  });
  process.stdout.write(result.stdout || '');
  process.stderr.write(result.stderr || '');
  if (result.error) throw result.error;
  if (result.status !== 0) throw new Error(`${file} failed: ${result.status}`);
  const count = key => Number((result.stdout.match(new RegExp(`^# ${key} (\\d+)$`, 'm')) || [])[1] || 0);
  if (requireCases && (count('tests') < 1 || count('pass') < 1 || count('skipped') || count('todo'))) {
    throw new Error(`${file} must run passing, unskipped tests`);
  }
}
try {
  run('test/connection-affinity.test.cjs', true);
  run('test/baseline-support.test.cjs', true);
} catch (error) {
  console.error(error.message);
  process.exitCode = 1;
}
