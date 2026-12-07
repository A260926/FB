import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {planRotation} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/rotation.json',import.meta.url)));
const z=planRotation(x);assert.equal(z.status,'ok');assert.equal(z.totalYield,14);assert.equal(z.totalWater,6);assert.equal(z.plan.length,6);for(let s=0;s<3;s++){assert(z.plan.filter(p=>p.season===s).reduce((v,p)=>v+x.crops.find(c=>c.id===p.cropId).water,0)<=2);}const locked=planRotation({...x,fixed:[{plotId:'A',season:0,cropId:'cereal'},{plotId:'B',season:0,cropId:'cereal'}]});assert.equal(locked.status,'infeasible');assert.equal(locked.plan,null);
console.log('case_e8ac89b5_CONSUMER_OK');
