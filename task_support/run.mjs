import fs from 'node:fs';
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
const mode=process.argv[2]||'target';
if(!['baseline','target'].includes(mode))throw Error('mode must be baseline or target');
if(mode==='target')for(const file of ['test/include-scope.mjs','demo/scopes.mjs'])if(!fs.existsSync(file))throw Error('Required module missing: '+file);
createRequire(import.meta.url)('./install.cjs');
async function runCases(mod,required=[]) {
  assert.ok(Array.isArray(mod.cases)&&mod.cases.length,'cases must be nonempty');
  const names=new Set();let total=0;
  for(const entry of mod.cases) {
    assert.equal(typeof entry.name,'string');assert.equal(typeof entry.run,'function');assert.ok(!names.has(entry.name),'duplicate case');names.add(entry.name);
    let count=0;
    const a=new Proxy(assert,{get(target,key){const fn=Reflect.get(target,key);return typeof fn==='function'?(...args)=>{count++;return fn(...args)}:fn;},apply(target,thisArg,args){count++;return Reflect.apply(target,thisArg,args)}});
    await entry.run(a);assert.ok(count>0,'No assertions: '+entry.name);total+=count;
  }
  for(const name of required)assert.ok(names.has(name),'Missing case: '+name);
  return {cases:[...names],assertions:total};
}
const baseline=await runCases(await import('./baseline.mjs'));
console.log('NUNJUCKS_BASELINE '+JSON.stringify(baseline));
if(mode==='target') {
  const result=await runCases(await import('../test/include-scope.mjs'),['snapshot','overrides','inheritance','concurrency','errors','compatibility']);
  const demo=await runCases(await import('../demo/scopes.mjs'));
  console.log('CHECK_TARGET '+JSON.stringify({result,demo}));
}
