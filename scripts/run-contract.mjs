import { spawnSync } from 'node:child_process';
import { readFileSync,writeFileSync,mkdirSync } from 'node:fs';
import assert from 'node:assert/strict';
const file='tests/sdjwt-contract.test.mjs';
assert.ok(readFileSync(file,'utf8').trim().length>0,'missing or empty contract tests');
mkdirSync('reports',{recursive:true});
const r=spawnSync(process.execPath,['--import','./scripts/register.mjs','--test','--test-reporter=tap',file],{encoding:'utf8',timeout:60000});
const log=(r.stdout||'')+(r.stderr||'');writeFileSync('reports/contract.tap',log);process.stdout.write(log);
assert.equal(r.error,undefined);assert.equal(r.signal,null);assert.equal(r.status,0,'test process failed');
for(const name of ['disclosure_graph','minimum_presentation','holder_binding','compatibility']){
 assert.match(log,new RegExp('(?:^|\\n)ok [0-9]+ - '+name+'(?:\\n|\\r| |$)'),'missing group '+name);
 assert.match(log,new RegExp('TASK_GROUP_DONE '+name+' checks=[1-9][0-9]*'),'empty group '+name);
}
assert.match(log,/# tests [4-9][0-9]*(?:\n|\r|$)|# tests [1-9][0-9]+(?:\n|\r|$)/);
for(const field of ['fail','cancelled','skipped','todo'])assert.match(log,new RegExp('# '+field+' 0(?:\\n|\\r|$)'));
assert.doesNotMatch(log,/# (?:SKIP|TODO)\b|not ok [0-9]/);
