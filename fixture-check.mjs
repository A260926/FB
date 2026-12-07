import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/ldpc.json',import.meta.url)));
assert.equal(x.H[0].length,x.llr.length);assert(x.H.every(r=>r.length===x.llr.length&&r.every(v=>v===0||v===1)));assert.equal(x.llr[3],-1);assert.equal(x.alpha,1);
console.log('case_06f077dc_INPUT_FIXTURE_OK');
