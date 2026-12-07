import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/labels.json',import.meta.url)));
assert.equal(x.sheet.rows*x.sheet.cols,6);assert.equal(x.sheet.usedSlots.length,2);assert.equal(x.calibration.logical.length,3);assert.equal(x.labels.length,2);
console.log('case_778462ec_INPUT_FIXTURE_OK');
