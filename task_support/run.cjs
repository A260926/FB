'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {fork, spawnSync} = require('node:child_process');
const root = path.resolve(__dirname, '..');
const groups = ['testInheritance', 'testSelection', 'testMutations'];
const baseline = () => {
  const result = spawnSync(process.execPath, [path.join(__dirname, 'baseline.cjs')], {cwd: root, stdio: 'inherit'});
  if (result.error) console.error(result.error);
  process.exitCode = result.status === 0 && !result.signal && !result.error ? 0 : 1;
};
const mode = process.argv[2] || 'baseline';
if (mode === 'baseline') baseline();
else if (mode === 'target') {
  const file = path.join(root, 'variant_checks.cjs');
  if (!fs.existsSync(file) || !fs.statSync(file).isFile() || !fs.readFileSync(file, 'utf8').trim()) {
    throw new Error('variant_checks.cjs must exist and contain checks');
  }
  const child = fork(path.join(__dirname, 'worker.cjs'), [file], {cwd: root, stdio: ['inherit', 'inherit', 'inherit', 'ipc']});
  const done = new Set();
  let complete = false;
  let malformed = false;
  const timer = setTimeout(() => { console.error('checks timed out'); child.kill(); }, 60000);
  child.on('message', message => {
    if (message && message.kind === 'group' && groups.includes(message.name) && Number.isSafeInteger(message.checks) && message.checks > 0 && !done.has(message.name)) done.add(message.name);
    else if (message && message.kind === 'complete' && done.size === groups.length && !complete) complete = true;
    else malformed = true;
  });
  child.on('error', error => { malformed = true; console.error(error); });
  child.on('exit', (code, signal) => {
    clearTimeout(timer);
    if (code !== 0 || signal || malformed || !complete || done.size !== groups.length) {
      console.error('TARGET_INCOMPLETE', {code, signal, complete, groups: [...done]});
      process.exitCode = 1;
    } else baseline();
  });
} else throw new Error('unknown mode: ' + mode);
