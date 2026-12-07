'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'..');process.chdir(root);
const env={...process.env,NODE_PATH:path.join(root,'vendor/runtime_modules')};
function run(file){const r=spawnSync(process.execPath,[file],{cwd:root,env,encoding:'utf8',timeout:25000,maxBuffer:4*1024*1024});process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');assert.equal(r.error,undefined,`${file} spawn failed`);assert.equal(r.signal,null,`${file} signalled`);assert.equal(r.status,0,`${file} exited ${r.status}`);}
const mode=process.argv[2]||'baseline';assert.ok(['baseline','target'].includes(mode));
if(mode==='target'){
 fs.rmSync('out',{recursive:true,force:true});fs.mkdirSync('out');
 for(const file of ['checks/shutdown.cjs','examples/drain.cjs'])assert.ok(fs.statSync(file).size>0,'missing/empty '+file);
 run('task_support/run-cases.cjs');
 const results=JSON.parse(fs.readFileSync('out/cases-result.json'));assert.equal(results.complete,true);assert.ok(results.cases.length>=3);for(const g of ['drain','force','isolation'])assert.ok(results.cases.some(x=>x.group===g&&x.checks>0));
 run('task_support/consumer.cjs');
 const result=JSON.parse(fs.readFileSync('out/shutdown.json'));assert.equal(result.natural,0);assert.equal(result.forced,1);assert.equal(result.closed,true);
 run('examples/drain.cjs');
}
run('task_support/baseline.cjs');
run('vendor/busboy/test/test.js');
console.log('RUN_COMPLETE '+mode);
