import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/knot.json',import.meta.url)));
assert.equal(x.crossings.length,2);assert.equal(x.edges.length,4);assert.equal(new Set(x.edges.flat().map(p=>p.join(':'))).size,8);assert.equal(x.freeLoops,0);
console.log('case_1cba293b_INPUT_FIXTURE_OK');
