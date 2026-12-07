import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {fitSeam,mapSeamPosition} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/seam.json',import.meta.url)));
const z=fitSeam(x);assert.deepEqual(z.errors,[]);assert(Math.abs(z.segments.reduce((s,v)=>s+v.targetLength,0)-10)<1e-9);assert(z.segments.every(s=>s.ratio>=.7-1e-10&&s.ratio<=1+1e-10));assert.equal(z.knots[0].bDistance,12);assert.equal(z.knots[z.knots.length-1].bDistance,0);const p=mapSeamPosition(z,{side:'a',distance:2.5});assert(Math.abs(p.otherDistance-9)<1e-8);
console.log('case_bde472de_CONSUMER_OK');
