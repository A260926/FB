import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/knitting.json',import.meta.url)));
assert.equal(x.pattern.castOn.S,4);assert.equal(x.pattern.castOn.M,6);assert.equal(x.pattern.rows.length,2);assert(x.pattern.rows[1].ops[0].cases.S.some(o=>o.type==='yo'));
console.log('case_93ebf091_INPUT_FIXTURE_OK');
