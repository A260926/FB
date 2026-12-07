import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {priceDay} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/fare.json',import.meta.url)));
const a=priceDay(x);assert.equal(a.total,950);assert.deepEqual(a.errors,[]);assert(a.tickets.some(t=>t.productId==='transfer'&&t.rideIds.join(',')==='r1,r2'));assert(a.tickets.some(t=>t.productId==='express'&&t.charged===450));assert.equal(a.capApplied,20);
console.log('case_3378df8f_CONSUMER_OK');
