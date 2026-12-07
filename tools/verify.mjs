import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
import {writeFileSync} from 'node:fs';
import {resolve} from 'node:path';
import {fileURLToPath, pathToFileURL} from 'node:url';
const required=['frames','availability','reconcile','hotkeys','lifecycle'];
const child=process.argv[2]==='--child';
const target=resolve(child ? process.argv[3] : (process.argv[2] || 'tests/context.test.mjs'));
if (!child) {
  const result=spawnSync(process.execPath,['--conditions=browser','--loader',fileURLToPath(new URL('./material-loader.mjs',import.meta.url)),fileURLToPath(import.meta.url),'--child',target],{encoding:'utf8',stdio:['ignore','pipe','pipe','pipe'],timeout:90000});
  if(result.stdout) process.stdout.write(result.stdout);
  if(result.stderr) process.stderr.write(result.stderr);
  let report;
  try { report=JSON.parse(result.output?.[3] || ''); } catch {}
  if(result.error || result.status!==0 || !report || report.completed!==true || !Array.isArray(report.cases) || JSON.stringify(report.cases.map(c=>c.name).sort())!==JSON.stringify([...required].sort()) || report.cases.some(c=>!Number.isInteger(c.assertions)||c.assertions<1)) {
    console.error('CONTEXT_TESTS_FAILED: missing, empty, skipped, assertion-free, timed out, or failed cases');
    process.exitCode=1;
  } else console.log('CONTEXT_TESTS_OK',JSON.stringify(report.cases));
} else {
  try {
    const {cases}=await import(pathToFileURL(target).href);
    assert.ok(Array.isArray(cases),'export const cases must be an array');
    assert.deepEqual(cases.map(c=>c.name).sort(),[...required].sort(),'all five named cases are required exactly once');
    const report=[];
    for(const entry of cases) {
      assert.equal(typeof entry.run,'function',entry.name+' requires run(check)');
      assert.ok(!('skip' in entry) && !('todo' in entry),'skip/todo cases are not supported');
      let count=0;
      const check=new Proxy(assert,{
        apply(fn,thisArg,args){count++;return Reflect.apply(fn,thisArg,args);},
        get(obj,key){const fn=Reflect.get(obj,key);return typeof fn==='function' ? (...args)=>{count++;return Reflect.apply(fn,obj,args);} : fn;}
      });
      let timer;
      try { await Promise.race([Promise.resolve().then(()=>entry.run(check)),new Promise((_,reject)=>{timer=setTimeout(()=>reject(new Error(entry.name+' timed out')),12000);})]); }
      finally {clearTimeout(timer);}
      assert.ok(count>0,entry.name+' executed no counted assertions');
      report.push({name:entry.name,assertions:count});
    }
    writeFileSync(3,JSON.stringify({completed:true,cases:report}));
    process.exitCode=0;
  } catch(error) {console.error(error);process.exitCode=1;}
}
