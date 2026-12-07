const fs = require('node:fs');
const cp = require('node:child_process');
const path = require('node:path');
const root = path.resolve(__dirname, '..');
const target = path.join(root, 'tests/host-scroll.test.cjs');
if (process.argv[2] !== 'target' || !fs.existsSync(target)) {
  console.error('Add tests/host-scroll.test.cjs for the host scroll contract.');
  process.exit(1);
}
const run = cp.spawnSync(process.execPath, ['--test', '--test-reporter=tap', target], {cwd:root,encoding:'utf8'});
process.stdout.write(run.stdout || ''); process.stderr.write(run.stderr || '');
if (run.status !== 0 || !/^# tests [1-9][0-9]*$/m.test(run.stdout || '')) process.exit(1);
const baseline = cp.spawnSync(process.execPath, ['--test','tests/baseline.test.cjs'], {cwd:root,stdio:'inherit'});
process.exit(baseline.status === 0 ? 0 : 1);
