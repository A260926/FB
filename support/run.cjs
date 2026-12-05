'use strict';
const path = require('node:path');
const fs = require('node:fs');
const assert = require('node:assert/strict');
const mode = process.argv[2];
if (!['baseline', 'target'].includes(mode)) throw Error('Usage: node support/run.cjs baseline|target');
require('./build.cjs')();
require('./baseline.cjs');
if (mode === 'target') {
  const file = path.resolve(__dirname, '../test/document-context.cjs');
  if (!fs.statSync(file).isFile()) throw Error('Missing document-context tests');
  const cases = require(file);
  (async () => {
    for (const name of ['creation', 'incremental', 'reentrant']) {
      if (typeof cases[name] !== 'function') throw Error('Missing case ' + name);
      let checks = 0;
      const counted = new Proxy(assert, {
        apply(target, self, args) {const result = Reflect.apply(target, self, args); checks++; return result;},
        get(target, key) {
          const method = target[key];
          if (typeof method !== 'function') return method;
          if (['equal','strictEqual','deepEqual','deepStrictEqual','notEqual','notStrictEqual','notDeepEqual','notDeepStrictEqual','ok','match','doesNotMatch','throws','doesNotThrow'].includes(key)) {
            return (...args) => {const result = method(...args); checks++; return result;};
          }
          return method;
        }
      });
      await cases[name](counted);
      if (checks < 3) throw Error(name + ': expected at least three content assertions');
      console.log(`CASE ${name} checks=${checks}`);
    }
    console.log('DOCUMENT_CONTEXT_COMPLETE cases=3');
  })().catch(error => {console.error(error); process.exitCode = 1;});
}
