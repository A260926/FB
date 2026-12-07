'use strict';
const fs=require('node:fs'),path=require('node:path'),{spawnSync}=require('node:child_process'),assert=require('node:assert/strict'),crypto=require('node:crypto');
const root=path.resolve(__dirname,'..');process.chdir(root);
function run(args){const r=spawnSync(process.execPath,args,{cwd:root,encoding:'utf8',timeout:60000});process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');assert.equal(r.status,0,'child failed '+args.join(' '));return r.stdout;}
(async()=>{
 if(process.argv[2]==='child'){
  const target=require(path.join(root,'tests/undo.cjs'));const counts={};
  for(const name of ['running','conflict','repeat']){assert.equal(typeof target[name],'function','missing '+name);let n=0;await target[name]((value,message)=>{n++;assert.equal(Boolean(value),true,message);});assert(n>0,'no assertions in '+name);counts[name]=n;}
  fs.writeFileSync(process.argv[3],JSON.stringify({nonce:process.argv[4],counts}));return;
 }
 assert.equal(process.argv[2],'target');
 for(const p of ['tests/undo.cjs','examples/undo.cjs'])assert(fs.statSync(p).size>0,'missing/empty '+p);
 fs.rmSync('task_support/output',{recursive:true,force:true});fs.mkdirSync('task_support/output',{recursive:true});
 run(['task_support/consumer.cjs']);
 const report='task_support/output/tests.json',nonce=crypto.randomUUID();run(['task_support/run.cjs','child',report,nonce]);
 const data=JSON.parse(fs.readFileSync(report));assert.equal(data.nonce,nonce);for(const key of ['running','conflict','repeat'])assert(data.counts[key]>0);
 run(['examples/undo.cjs','task_support/output/example.json']);
 assert.deepEqual(JSON.parse(fs.readFileSync('task_support/output/example.json')),{state:'undone',published:0,pages:0});
 run(['tests/baseline.cjs']);console.log('FOLIO_TARGET_OK');
})().catch(e=>{console.error(e);process.exitCode=1;});
