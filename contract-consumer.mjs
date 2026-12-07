import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {resolveVersions} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/catalog.json',import.meta.url)));
const z=resolveVersions(x);assert.equal(z.status,'resolved');assert.deepEqual(z.selection,{A:'1.0.0',B:'1.0.0',C:'1.0.0'});assert.equal(z.changedCount,2);const bad=resolveVersions({...x,roots:{A:'=2.0.0',B:'=1.0.0'}});assert.equal(bad.status,'unsat');assert.deepEqual([...bad.conflictRoots].sort(),['A','B']);
console.log('case_096d7355_CONSUMER_OK');
