const fs=require('node:fs');const path=require('node:path');
const assert=require('node:assert/strict');const fixture=require('./http-fixture.cjs');
const baseline=process.argv.includes('--baseline');
const modules=baseline?['tests/baseline.cjs']:['tests/baseline.cjs','tests/renewal.test.cjs'];
let count=0;
const check=(condition,message)=>{count++;assert.ok(condition,message);};
(async()=>{
 for(const file of modules){
  if(!fs.existsSync(file))throw Error('Required test file missing: '+file);
  const run=require(path.resolve(file));if(typeof run!=='function')throw Error(file+' must export async run(h)');
  const before=count;const label=await run({check,assert,...fixture});
  if(count===before)throw Error(file+' ran no assertions');
  console.log(label||file+' passed');
 }
 console.log('ASSERTIONS='+count);
})().catch(err=>{console.error(err);process.exitCode=1;});
