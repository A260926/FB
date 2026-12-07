import fs from 'node:fs';
import * as Y from '../src/index.js';
import nodeAssert from 'node:assert/strict';
const mode=process.argv[2];
if(mode==='baseline')await (await import('./baseline.mjs')).default({Y});
else {
 const file=new URL('../test/multivalue-map.mjs',import.meta.url);
 if(!fs.existsSync(file)||!fs.readFileSync(file,'utf8').trim())throw new Error('Missing target tests');
 const required=new Set(['causality','updates','events','lifecycle','compatibility']),done=new Set();let checks=0;
 const assert=new Proxy(nodeAssert,{get(obj,key){const v=obj[key];return typeof v==='function'?(...args)=>{checks++;return v(...args);}:v;}});
 const run=async(name,fn)=>{
  if(!required.has(name)||done.has(name))throw new Error('Unknown or duplicate group '+name);
  const before=checks;await fn(assert);if(checks===before)throw new Error('No assertions in '+name);
  done.add(name);console.log('PASS '+name);
 };
 const target=(await import(file.href)).default;
 if(typeof target!=='function')throw new Error('Target must export default function');
 await target({Y,run});
 for(const name of required)if(!done.has(name))throw new Error('Missing group '+name);
 console.log('TARGET_PASS groups='+done.size+' assertions='+checks);
}
