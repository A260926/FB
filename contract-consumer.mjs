import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {layoutLabels} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/labels.json',import.meta.url)));
const z=layoutLabels(x);assert.deepEqual(z.errors,[]);assert.deepEqual(z.placements.map(p=>p.labelId),['sample-a','sample-b']);assert.deepEqual(z.placements.map(p=>p.slotIndex),[1,2]);assert.equal(z.placements[0].x,35);assert.equal(z.placements[0].y,5);assert.deepEqual(z.placements[0].transform,[1,0,0,1,0,0]);
console.log('case_778462ec_CONSUMER_OK');
