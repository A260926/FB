'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

// Load only the public case registry; assertion counts belong to this driver.
test('multipart regression', async t => {
  const file = path.join(__dirname, '../test/multipart.test.cjs');
  assert.ok(fs.statSync(file).size > 0, 'add test/multipart.test.cjs');
  const registry = require(file);
  assert.ok(registry && Array.isArray(registry.cases), 'export { cases: [...] }');
  assert.ok(registry.cases.length > 0, 'register at least one case');
  const names = new Set();
  for (const entry of registry.cases) {
    assert.ok(entry && typeof entry.name === 'string' && entry.name.trim(), 'case needs a name');
    assert.ok(!names.has(entry.name), 'duplicate case name: ' + entry.name);
    names.add(entry.name);
    assert.equal(typeof entry.run, 'function', 'case needs run(check)');
    assert.ok(!entry.skip && !entry.todo, 'skip/todo is not supported');
  }
  for (const entry of registry.cases) {
    await t.test(entry.name, async () => {
      let assertions = 0;
      let failure;
      let active = true;
      const invoke = (fn, args) => {
        assert.ok(active, 'await assertions before returning from run(check)');
        assertions++;
        try { return fn(...args); }
        catch (error) { failure ||= error; throw error; }
      };
      const check = (condition, message) => invoke(assert.ok, [condition, message]);
      for (const method of ['equal', 'deepEqual', 'match']) {
        check[method] = (...args) => invoke(assert[method], args);
      }
      Object.freeze(check);
      try {
        await entry.run(check);
        if (failure) throw failure;
        assert.ok(assertions > 0, 'case must execute a check assertion: ' + entry.name);
      } finally {
        active = false;
      }
    });
  }
});
