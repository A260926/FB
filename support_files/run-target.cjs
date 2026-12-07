// Launch the future regression file. This file supplies no feature or test cases.
const { spawnSync } = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
process.chdir(path.join(__dirname, '..'));
const target = 'tests/page-connections.test.mjs';
if (!fs.existsSync(target)) {
  console.error('Missing target regression file: ' + target);
  process.exit(1);
}
const result = spawnSync(process.execPath,
  ['--test', '--test-reporter=tap', target], { encoding: 'utf8' });
process.stdout.write(result.stdout || '');
process.stderr.write(result.stderr || '');
if (result.error) throw result.error;
const count = Number(result.stdout?.match(/^# tests (\d+)$/m)?.[1] || 0);
const passed = Number(result.stdout?.match(/^# pass (\d+)$/m)?.[1] || 0);
if (result.status !== 0 || count === 0 || passed === 0) process.exit(1);
