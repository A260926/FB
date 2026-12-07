'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {run} = require('node:test');

async function main() {
  const target = path.join(__dirname, 'route-retirement.test.cjs');
  if (!fs.existsSync(target)) throw new Error('Missing test/route-retirement.test.cjs');
  const required = new Set(['index.js', 'page.js', 'page.mjs'].map(x => 'routeRetirement:' + x));
  let failed = false;
  for await (const event of run({files: [target, path.join(__dirname, 'baseline-support.test.cjs')], concurrency: 1})) {
    const data = event.data;
    if (event.type === 'test:pass') {
      console.log('PASS ' + data.name);
      if (data.details.type === 'test' && !data.skip && !data.todo &&
          path.resolve(data.file || '') === target) required.delete(data.name);
    } else if (event.type === 'test:fail') {
      failed = true;
      console.error('FAIL ' + data.name, data.details.error);
    }
  }
  if (required.size) throw new Error('Target tests did not pass without skipping: ' + [...required].join(', '));
  if (failed) throw new Error('Test failures');
}
main().catch(error => { console.error(error.message); process.exitCode = 1; });
