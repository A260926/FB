import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/fairness.json',import.meta.url)));
assert.equal(Object.keys(x.capacities).length,2);assert.equal(x.tenants.length,2);assert.notEqual(x.tenants[0].demand.cpu,x.tenants[0].demand.memory);assert(x.tenants.every(t=>t.weight>0));
console.log('case_d81cdf22_INPUT_FIXTURE_OK');
