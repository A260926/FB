import assert from 'node:assert/strict';
import {spawnSync,spawn} from 'node:child_process';
import {stat,rm,readFile} from 'node:fs/promises';
import os from 'node:os';import path from 'node:path';
const mode=process.argv[2];assert(['baseline','target','serve'].includes(mode),'baseline|target|serve');
const env={...process.env,GOENV:'off',GOFLAGS:'',GOPROXY:'off',GOSUMDB:'off',GOTOOLCHAIN:'local',CGO_ENABLED:'0',GOCACHE:path.join(os.tmpdir(),'CHECK-go-cache'),GOMODCACHE:path.join(os.tmpdir(),'CHECK-mod-cache')};
function go(args){const r=spawnSync('go',args,{env,encoding:'utf8',timeout:120000,maxBuffer:8*1024*1024});process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');assert.equal(r.status,0,r.error?.message||'go command failed');return r.stdout}
function tests(pkg,names,observed=false){const text=go(['test','-tags','partial_target','-json','-count=1','-timeout=30s',pkg]);const events=text.split('\n').filter(x=>x.startsWith('{')).map(x=>JSON.parse(x));assert(events.length,'zero test events');assert(!events.some(x=>['fail','skip'].includes(x.Action)),'failed/skipped tests');for(const name of names){assert(events.some(x=>x.Test===name&&x.Action==='run'),'not run '+name);assert(events.some(x=>x.Test===name&&x.Action==='pass'),'not pass '+name);if(observed)assert(events.some(x=>{const a=(x.Output||'').trim().split(/\s+/);return x.Test===name&&a[0]==='TASK_ASSERT'&&a[1]===name&&Number(a[2])>0}),'zero observed assertions '+name)}}
if(mode==='baseline')go(['run','./cmd/baseline']);
if(mode==='serve'){const child=spawn('go',['run','-tags','partial_target','./cmd/server'],{env,stdio:'inherit'});await new Promise((resolve,reject)=>{child.once('error',reject);child.once('exit',code=>{process.exitCode=code??1;resolve()})})}
if(mode==='target'){
 for(const f of ['partial.go','regression/partial_test.go','examples/partial/example.go'])assert((await stat(f)).size>40,'missing or empty '+f);
 tests('./contract',['TestFixedFreeze','TestFixedKnownBuiltin','TestFixedLazy','TestFixedBindings','TestFixedNilAndReject','TestFixedIsolation','TestFixedHTTP']);
 tests('./regression',['TestPartialBranches','TestPartialBindings','TestPartialIsolation','TestPartialErrors'],true);
 await rm('.output',{recursive:true,force:true});go(['run','-tags','partial_target','./cmd/example']);
 const output=JSON.parse(await readFile('.output/example.json','utf8'));assert(Array.isArray(output.views)&&output.views.length>=2);go(['run','./cmd/baseline']);
 console.log('TARGET CHECK: fixed consumers, counted regressions, observed fresh example and production baseline passed');
}
