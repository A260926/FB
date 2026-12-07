import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/rotation.json',import.meta.url)));
assert.equal(x.seasons,3);assert.equal(x.plots.length,2);assert(x.crops.some(c=>c.nitrogenDelta<0));assert(x.crops.some(c=>c.nitrogenDelta>0));assert.equal(x.waterBudget.length,x.seasons);
console.log('case_e8ac89b5_INPUT_FIXTURE_OK');
