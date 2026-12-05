import assert from 'node:assert/strict';
import loose from 'node:assert';
import { syncBuiltinESMExports } from 'node:module';
let count=0;
for (const obj of new Set([assert,loose])) {
 for(const key of Object.keys(obj)) {
  if(typeof obj[key]!=='function' || key==='AssertionError' || key==='CallTracker' || key==='strict') continue;
  const fn=obj[key]; obj[key]=function(...args){count++;return Reflect.apply(fn,this,args);};
 }
}
syncBuiltinESMExports();
process.on('exit',()=>console.log('__CONTENT_ASSERTIONS__ '+count));
