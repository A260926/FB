import {fork, spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';

const built = spawnSync(process.execPath, ['support/build.mjs'], {stdio: 'inherit'});
assert.equal(built.status, 0, 'source build failed');
const child = fork(fileURLToPath(new URL('./target-child.mjs', import.meta.url)), [], {
  stdio: ['ignore', 'inherit', 'inherit', 'ipc']
});
let report;
let messages = 0;
const timeout = setTimeout(() => {child.kill('SIGKILL');}, 30000);
child.on('message', message => {messages++; report = message;});
child.on('error', error => {console.error(error); process.exitCode = 1;});
child.on('exit', (code, signal) => {
  clearTimeout(timeout);
  try {
    assert.equal(signal, null, 'scenario process was terminated');
    assert.equal(code, 0, 'scenario process failed');
    assert.equal(messages, 1, 'missing or repeated completion report');
    assert.equal(report?.kind, 'completed');
    for (const group of ['ordinary', 'path', 'validation', 'transition']) {
      assert.ok(Number.isSafeInteger(report.counts[group]) && report.counts[group] > 0,
        `missing completed group: ${group}`);
    }
    console.log('PASS complete stepper flow scenarios');
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
});
