'use strict';
const assert=require('node:assert/strict');const fs=require('node:fs');const path=require('node:path');const {spawnSync}=require('node:child_process');
async function main(){
 let complete=false;process.on('exit',code=>{if(!complete&&code===0){console.error('incomplete target');process.exitCode=1;}});
 const mode=process.argv[2]||'target';assert.ok(['baseline','target'].includes(mode));await require('../test/baseline.cjs').run();await require('../test/transport-baseline.cjs').run();
 if(mode==='target') {
  for(const name of ['test/lifecycle.cjs','examples/lifecycle.cjs'])assert.ok(fs.existsSync(name)&&fs.statSync(name).size>0,'missing/empty '+name);
  const suite=require('../test/lifecycle.cjs');
  for(const group of ['reasons','retry','reentrant','page']){assert.equal(typeof suite[group],'function','missing '+group);let n=0;const t={check(v,m){n++;assert.ok(v,m);},equal(a,b,m){n++;assert.equal(a,b,m);},deepEqual(a,b,m){n++;assert.deepEqual(a,b,m);}};await suite[group](t);assert.ok(n>0,'no assertions '+group);console.log('GROUP '+group+' assertions='+n);}
  await require('./consumer.cjs').run();
  const out=path.resolve('.output/lifecycle.json');fs.mkdirSync(path.dirname(out),{recursive:true});fs.rmSync(out,{force:true});const child=spawnSync(process.execPath,['examples/lifecycle.cjs',out],{encoding:'utf8',timeout:15000});process.stdout.write(child.stdout||'');process.stderr.write(child.stderr||'');assert.equal(child.status,0,'example failed');assert.ok(fs.existsSync(out)&&fs.statSync(out).size>0,'fresh output required');const value=JSON.parse(fs.readFileSync(out,'utf8'));assert.deepEqual(value.messages,[{id:'1',text:'first'},{id:'2',text:'second'}]);assert.deepEqual(value.urls,['/events','/events?lastEventId=1']);console.log('EXAMPLE fresh messages=2 connections=2');
 }
 console.log('COMPLETE CHECK '+mode);complete=true;
}
const watchdog=setTimeout(()=>{console.error('runner timeout');process.exit(1);},45000);main().then(()=>clearTimeout(watchdog),e=>{clearTimeout(watchdog);console.error(e);process.exitCode=1;});
