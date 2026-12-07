const assert = require('node:assert/strict');
const cases = [];
function test(name, fn, options = {}) {
  if (typeof fn !== 'function') throw new TypeError('test needs a callback');
  cases.push({ name, fn, options });
}
async function execute(expected) {
  assert.deepEqual(cases.map(row => row.name).sort(), [...expected].sort(), 'required groups must each register exactly once');
  const result = [];
  for (const row of cases) {
    assert.equal(Boolean(row.options.skip || row.options.todo), false, 'skipped groups are not successful evidence');
    let checks = 0;
    const t = {};
    for (const key of ['ok', 'equal', 'notEqual', 'deepEqual', 'notDeepEqual', 'match', 'throws']) {
      t[key] = (...args) => { const value = assert[key](...args); checks++; return value; };
    }
    t.rejects = async (...args) => { await assert.rejects(...args); checks++; };
    await row.fn(t);
    assert.ok(checks > 0, row.name + ' executed no assertions');
    result.push({ name: row.name, assertions: checks });
    console.log('PASS', row.name, checks);
  }
  return result;
}
module.exports = { test, execute };
