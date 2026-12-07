const assert=require('node:assert/strict');
const {pathToFileURL}=require('node:url');
const path=require('node:path');
(async()=>{
 const [mode,nonce,target,raw]=process.argv.slice(2);const required=JSON.parse(raw);
 const {load}=await import('./load.mjs');const env=await load();
 const counts={};let current=mode==='baseline'?'baseline':null;
 const check={};for(const name of ['ok','equal','notEqual','deepEqual','throws','match'])check[name]=(...args)=>{if(!current)throw Error('assert outside group');assert[name](...args);counts[current]=(counts[current]||0)+1;};
 check.near=(a,b,eps=1e-8)=>{assert.ok(Number.isFinite(a)&&Number.isFinite(b)&&Math.abs(a-b)<=eps,`${a} != ${b}`);if(!current)throw Error('assert outside group');counts[current]=(counts[current]||0)+1;};
 const seen=new Set();
 const group=async(name,fn)=>{assert.ok(required.includes(name)&&!seen.has(name));seen.add(name);current=name;await fn();assert.ok(counts[name]>=2,'group needs executed assertions');current=null;};
 const mod=await import(pathToFileURL(path.resolve(mode==='baseline'?'task_support/baseline.mjs':target)));
 const run=mod.default;assert.equal(typeof run,'function','default export must be a function');
 await run({check,group,env});
 if(mode==='target')for(const name of required)assert.ok(seen.has(name),'missing group '+name);
 assert.ok(Object.values(counts).reduce((a,b)=>a+b,0)>=2);
 process.send({nonce,ok:true,groups:counts});
})().catch(e=>{console.error(e.stack||e);process.exitCode=1;});
