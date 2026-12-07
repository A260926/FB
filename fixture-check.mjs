import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/fare.json',import.meta.url)));
assert.equal(x.dailyCap,500);assert.equal(x.serviceDayStartMinute,240);assert.equal(x.rides.length,4);assert(x.products.some(p=>!p.capEligible));assert(x.products.some(p=>p.maxRides===2));
console.log('case_3378df8f_INPUT_FIXTURE_OK');
