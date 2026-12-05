"use strict";
const fs=require('node:fs'),path=require('node:path'),Module=require('node:module');
const root=path.resolve(__dirname,'..');
let completed=false;process.on('exit',()=>{if(!completed)process.exitCode=1;});
const requested=process.argv[2];
if (!requested || !/^examples\/[a-z-]+\.cjs$/.test(requested)) throw new Error('expected example entry');
const entry=path.join(root,requested);
if (!fs.existsSync(entry) || !fs.readFileSync(entry,'utf8').trim()) throw new Error('example entry missing or empty');
const assertions=require('node:assert/strict');
const originalLoad=Module._load;
let passed=0,failed=0;
const wrapped=new Proxy(assertions,{
  apply(target,self,args){try{const v=Reflect.apply(target,self,args);passed++;return v;}catch(e){failed++;throw e;}},
  get(target,key){const fn=target[key];if(typeof fn!=='function')return fn;return (...args)=>{
    try{const v=Reflect.apply(fn,target,args);if(v&&typeof v.then==='function')return v.then(x=>{passed++;return x;},e=>{failed++;throw e;});passed++;return v;}
    catch(e){failed++;throw e;}
  };}
});
Module._load=function(id,parent,isMain){
  if(id==='assert'||id==='node:assert'||id==='assert/strict'||id==='node:assert/strict')return wrapped;
  if(parent && path.resolve(parent.filename)===entry && /baseline\.cjs$/.test(id)) throw new Error('example must run its own scenario');
  return originalLoad.call(this,id,parent,isMain);
};
(async()=>{
  const m=require(entry);if(typeof m.run!=='function')throw new Error('example must export async run()');
  await m.run();
  Module._load=originalLoad;
  if(passed<6||failed)throw new Error('example needs successful assertions: '+JSON.stringify({passed,failed}));
  if(!Object.keys(require.cache).some(p=>p.startsWith(path.join(root,'.build')+path.sep)))throw new Error('production modules not loaded');
  await require('./check-capability.cjs')();
  completed=true;
  console.log('demo_assertions='+passed+' capability_check=passed');
})().catch(e=>{Module._load=originalLoad;console.error(e);process.exitCode=1;});
