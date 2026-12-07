import { rmSync,mkdirSync,readFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import assert from 'node:assert/strict';
rmSync('reports',{recursive:true,force:true});mkdirSync('reports');
function run(args){const r=spawnSync(process.execPath,args,{stdio:'inherit',timeout:90000});assert.equal(r.error,undefined);assert.equal(r.signal,null);assert.equal(r.status,0,'child command failed')}
run(['scripts/run-contract.mjs']);
run(['--import','./scripts/register.mjs','examples/credential-demo.mjs']);
const report=JSON.parse(readFileSync('reports/demo.json','utf8'));
assert.deepEqual(report.address,{country:'JP',city:'Tokyo'});assert.equal(report.disclosureCount,2);assert.equal(report.wrongNonceRejected,true);
run(['--import','./scripts/register.mjs','scripts/baseline.mjs']);
