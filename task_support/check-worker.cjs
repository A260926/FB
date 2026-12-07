'use strict';
const assert=require('node:assert/strict');
(async()=>{const {cases}=require('../test/anchored-overlay.cjs');
 const groups=['frame','visibility','stacking'];
 assert.deepEqual(Object.keys(cases).sort(),groups.slice().sort());
 for(const group of groups){let n=0;const check=(value,label)=>{n++;assert.ok(value,label)};
 check.equal=(a,b,label)=>{n++;assert.equal(a,b,label)};check.deepEqual=(a,b,label)=>{n++;assert.deepEqual(a,b,label)};
 assert.equal(typeof cases[group],'function');await cases[group](check);assert.ok(n>0,group+' has no checks');
 console.log('GROUP '+group+' checks='+n+' COMPLETE');}
 console.log('CHECKS_COMPLETE');})().catch(e=>{console.error(e);process.exitCode=1});
