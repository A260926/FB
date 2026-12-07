import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/roadmap.json',import.meta.url)));
assert.equal(x.measures.length,6);assert.equal(x.repeats[0].end,4);assert.equal(x.repeats[0].endings.length,2);assert.equal(x.navigation.m6.kind,'ds');assert.equal(x.coda.C,4);
console.log('case_8946f1b0_INPUT_FIXTURE_OK');
