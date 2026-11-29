const assert=require('node:assert/strict');
const path=require('node:path');
const fs=require('node:fs');
const verb=require('./load-verb.cjs');
const api=require('../src/js/displaced-surface.cjs');
const target=require('../tests/target.cjs');
assert(target && typeof target==='object');
const groups=['Displacement','Seams','Refinement'];
let total=0;
for(const group of groups){
 assert.equal(typeof target[group],'function',`missing ${group}`);
 let checks=0;
 const check=(condition,message)=>{++checks;assert(condition,message||'condition failed');};
 const result=target[group](check,{verb,api});
 assert(!result||typeof result.then!=='function','synchronous callbacks required');
 assert(checks>0,`${group}: no assertions`);
 total+=checks;console.log(`GROUP ${group} checks=${checks} COMPLETE`);
}
console.log(`TARGET_COMPLETE checks=${total}`);
