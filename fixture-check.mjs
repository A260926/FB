import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/packing.json',import.meta.url)));
assert.equal(x.items.length,3);assert.equal(x.boxes.length,2);assert(x.boxes[0].blocked.length);assert.equal(x.items.reduce((s,v)=>s+v.weight,0),10);
console.log('case_796557b4_INPUT_FIXTURE_OK');
