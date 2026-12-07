import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/seam.json',import.meta.url)));
assert.equal(x.direction,'reverse');assert.equal(x.matches.length,3);assert.equal(x.b.segments.length,4);assert.equal(x.a.notches[2].distance,10);assert.equal(x.b.notches[2].distance,12);
console.log('case_bde472de_INPUT_FIXTURE_OK');
