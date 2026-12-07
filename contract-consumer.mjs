import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {allocateFairly} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/fairness.json',import.meta.url)));
const z=allocateFairly(x);assert.equal(z.status,'ok');assert(Math.abs(z.allocations.A-2)<1e-9);assert(Math.abs(z.allocations.B-2)<1e-9);assert(Math.abs(z.used.cpu-10)<1e-9);const weighted=allocateFairly({...x,tenants:x.tenants.map(t=>({...t,weight:t.id==='A'?2:1}))});assert(Math.abs(weighted.allocations.A-20/9)<1e-8);assert(Math.abs(weighted.allocations.B-10/9)<1e-8);const bad=allocateFairly({...x,tenants:x.tenants.map(t=>({...t,minUnits:t.id==='A'?3:0}))});assert.equal(bad.status,'infeasible');assert.equal(bad.allocations,null);
console.log('case_d81cdf22_CONSUMER_OK');
