const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const { spawnSync } = require('node:child_process');
const config = require('./config.json');
const root = path.resolve(__dirname, '..');
const mode = process.argv[2];
if (!['baseline', 'target'].includes(mode)) throw new Error('use baseline or target');
let exit = 1;
if (mode === 'baseline') {
  const result = spawnSync(process.execPath, [path.join(__dirname, 'baseline.cjs')], { cwd: root, stdio: 'inherit', timeout: 30000 });
  exit = result.status === 0 && !result.error ? 0 : 1;
} else {
  const target = path.join(root, config.target);
  if (!fs.existsSync(target) || fs.statSync(target).size === 0) throw new Error('target test file missing or empty: ' + config.target);
  const temporary = fs.mkdtempSync(path.join(os.tmpdir(), 'task-run-'));
  const report = path.join(temporary, 'report.json');
  try {
    const result = spawnSync(process.execPath, [path.join(__dirname, 'bootstrap.cjs'), target], {
      cwd: root, stdio: 'inherit', timeout: 45000,
      env: { ...process.env, TASK_REPORT: report, TASK_GROUPS: JSON.stringify(config.groups) }
    });
    if (result.status === 0 && !result.error && fs.existsSync(report)) {
      const evidence = JSON.parse(fs.readFileSync(report));
      if (evidence.length === config.groups.length && evidence.every(row => Number.isInteger(row.assertions) && row.assertions > 0)
          && JSON.stringify(evidence.map(row => row.name).sort()) === JSON.stringify([...config.groups].sort())) exit = 0;
    }
  } finally { fs.rmSync(temporary, { recursive: true, force: true }); }
}
if (exit) console.error('RUN FAILED: process, groups, and assertion evidence must all succeed');
process.exitCode = exit;
