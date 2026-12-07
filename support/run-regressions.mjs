import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import {resolve} from 'node:path';

// Completion is received from the fixed worker, never parsed from test stdout.
const target = resolve(process.argv[2] || 'tests/dispatch.test.mjs');
const worker = fileURLToPath(new URL('./regression-worker.mjs', import.meta.url));
const child = spawn(process.execPath, [worker, target], {stdio: ['ignore', 'pipe', 'pipe', 'ipc']});
let receipt;
let protocolError = false;
let timedOut = false;
child.stdout.pipe(process.stdout);
child.stderr.pipe(process.stderr);
child.on('message', message => {
  if (receipt) protocolError = true;
  receipt = message;
});
const timer = setTimeout(() => { timedOut = true; child.kill('SIGKILL'); }, 90000);
try {
  const exit = await new Promise((accept, reject) => {
    child.once('error', reject);
    child.once('close', (code, signal) => accept({code, signal}));
  });
  assert.ok(!timedOut, 'regressions timed out');
  assert.equal(exit.code, 0, 'regression process failed: ' + exit.signal);
  assert.ok(!protocolError && receipt?.type === 'regressions-complete', 'missing/invalid completion receipt');
  assert.ok(Array.isArray(receipt.cases) && receipt.cases.length > 0, 'zero cases');
  for (const row of receipt.cases) {
    assert.ok(typeof row.name === 'string' && row.name.trim(), 'unnamed case');
    assert.ok(Number.isSafeInteger(row.assertions) && row.assertions > 0, 'zero assertions: ' + row.name);
  }
  console.log('REGRESSIONS_OK ' + JSON.stringify(receipt.cases));
} finally {
  clearTimeout(timer);
  if (child.exitCode === null && child.signalCode === null) child.kill('SIGKILL');
}
