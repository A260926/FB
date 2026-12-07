import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';

const {cases} = await import(pathToFileURL(process.argv[2]).href);
assert.ok(Array.isArray(cases) && cases.length > 0, 'export a nonempty cases array');
const names = new Set();
const rows = [];
for (const entry of cases) {
  assert.ok(entry && typeof entry === 'object', 'invalid case');
  assert.deepEqual(Object.keys(entry).sort(), ['name', 'run'], 'cases support only name and run; skip/todo are not allowed');
  assert.ok(typeof entry.name === 'string' && entry.name.trim(), 'case name required');
  assert.ok(!names.has(entry.name), 'duplicate case name');
  assert.equal(typeof entry.run, 'function', 'case run must be a function');
  names.add(entry.name);
  let assertions = 0;
  let failures = 0;
  let closed = false;
  const check = Object.freeze(Object.fromEntries([
    ['ok', assert.ok], ['equal', assert.strictEqual],
    ['deepEqual', assert.deepStrictEqual], ['throws', assert.throws]
  ].map(([name, operation]) => [name, (...args) => {
    assert.ok(!closed, 'assertion after case completion');
    try {
      const value = operation(...args);
      assertions++;
      return value;
    } catch (error) {
      failures++;
      throw error;
    }
  }])));
  try {
    await entry.run(check);
  } finally {
    closed = true;
  }
  assert.equal(failures, 0, 'case caught a failed assertion: ' + entry.name);
  assert.ok(assertions > 0, 'zero assertions: ' + entry.name);
  rows.push({name: entry.name, assertions});
}
for (const name of ["recipientChoice", "cancellationBoundary", "windowHandoff", "nativeTransport"]) assert.ok(names.has(name), 'missing required case '+name);
assert.equal(typeof process.send, 'function', 'run through tools/run-regressions.mjs');
await new Promise((accept, reject) => process.send(
  {type: 'regressions-complete', cases: rows}, error => error ? reject(error) : accept()
));
process.disconnect();
