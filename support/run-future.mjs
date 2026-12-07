import {fork} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';

assert.ok(process.argv[2], 'missing future test file argument');
const child = fork(fileURLToPath(new URL('./target-child.mjs', import.meta.url)), [process.argv[2]], {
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
    for (const group of ['ordinary', 'retain', 'measure', 'release']) {
      assert.ok(Number.isSafeInteger(report.counts[group]) && report.counts[group] > 0,
        `missing completed group: ${group}`);
    }
    console.log('PASS complete retained-item scenarios');
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
});
