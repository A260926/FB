import fs from 'node:fs';import assert from 'node:assert/strict';import {spawnSync} from 'node:child_process';import {pathToFileURL} from 'node:url';
const groups=['inheritance','topology','reentrant','lifetime'];const marker='CONTEXT_RECEIPT:';
if(process.argv.includes('--worker')){
 const {installDOM}=await import('./dom.mjs');installDOM();
 const mod=await import(pathToFileURL(process.cwd()+'/test/context-contract.mjs'));assert.deepEqual(Object.keys(mod.cases).sort(),[...groups].sort());const results=[];
 for(const name of groups){assert.equal(typeof mod.cases[name],'function');let count=0;const check=(a,b,label)=>{assert.deepEqual(a,b,label);count++};check.ok=(a,label)=>{assert.ok(a,label);count++};await mod.cases[name](check);assert.ok(count>0,'no assertions in '+name);results.push({name,checks:count})}
 console.log(marker+JSON.stringify(results));
}else{assert.ok(fs.existsSync('test/context-contract.mjs'),'missing test/context-contract.mjs');const r=spawnSync(process.execPath,['task_support/run-target.mjs','--worker'],{encoding:'utf8',timeout:90000,maxBuffer:1048576});process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');assert.equal(r.status,0,r.error?.message||'worker failed');const lines=(r.stdout||'').split('\n').filter(x=>x.startsWith(marker));assert.equal(lines.length,1,'worker did not finish');const records=JSON.parse(lines[0].slice(marker.length));assert.deepEqual(records.map(x=>x.name),groups);assert.ok(records.every(x=>x.checks>0));console.log('CONTEXT_TARGET_OK')}
