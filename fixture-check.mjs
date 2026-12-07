import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/network.json',import.meta.url)));
assert.equal(x.variables.length,3);for(const v of x.variables){assert(v.cpt.every(r=>Math.abs(r.reduce((a,b)=>a+b,0)-1)<1e-12));}assert.equal(x.variables[2].cpt.length,4);assert.equal(x.evidence.hard.Wet,'true');
console.log('case_fd0023c2_INPUT_FIXTURE_OK');
