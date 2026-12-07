'use strict';
const assert = require('node:assert/strict');
const groups = ['testInheritance', 'testSelection', 'testMutations'];
(async () => {
  const suite = require(process.argv[2]);
  for (const name of groups) {
    if (typeof suite[name] !== 'function') throw new Error('missing group: ' + name);
    let checks = 0;
    const c = Object.freeze({
      check(ok, message) { checks++; assert.ok(ok, message); },
      equal(actual, expected, message) { checks++; assert.deepStrictEqual(actual, expected, message); },
      throws(body, expected, message) { checks++; assert.throws(body, expected, message); },
      skip() { throw new Error('skipped groups are not allowed'); }
    });
    await suite[name](c);
    if (checks === 0) throw new Error('no content assertions in ' + name);
    console.log('TASK_GROUP_DONE ' + name + ' checks=' + checks);
    process.send({kind: 'group', name, checks});
  }
  process.send({kind: 'complete'}, () => process.disconnect());
})().catch(error => { console.error(error); process.exitCode = 1; if (process.connected) process.disconnect(); });
