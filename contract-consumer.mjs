import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {planPacking} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/packing.json',import.meta.url)));
const z=planPacking(x);assert.deepEqual(z.errors,[]);assert.equal(z.placements.length,3);assert.equal(z.boxesUsed,1);assert.equal(new Set(z.placements.map(p=>p.itemId)).size,3);for(const p of z.placements){const a=x.items.find(i=>i.id===p.itemId);assert.equal(a.candidates[p.candidateIndex].boxId,p.boxId);}
console.log('case_796557b4_CONSUMER_OK');
