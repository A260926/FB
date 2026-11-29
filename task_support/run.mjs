import fs from 'node:fs';import os from 'node:os';import path from 'node:path';import cp from 'node:child_process';import assert from 'node:assert/strict';import {fileURLToPath} from 'node:url';
process.chdir(fileURLToPath(new URL('..',import.meta.url)));
const mode=process.argv[2]??'baseline';assert(['baseline','target'].includes(mode));
function run(file,args=[]){const r=cp.spawnSync(process.execPath,[...process.execArgv,file,...args],{encoding:'utf8',timeout:120000});process.stdout.write(r.stdout??'');process.stderr.write(r.stderr??'');assert(!r.error&&r.status===0,`ENTRY_FAILED ${file} status=${r.status}`);return r.stdout;}
if(mode==='target'){
 const target='tests/shader-reload.target.mjs',example='examples/shader-reload.mjs';assert(fs.statSync(target).size>0,'EMPTY_TARGET');assert(fs.statSync(example).size>0,'EMPTY_EXAMPLE');
 run('task_support/api-consumer.mjs');
 const output=run('task_support/cases.mjs',[target]);
 for(const g of ['dependencies','transaction','rebinding'])assert(new RegExp(`^GROUP ${g} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$`,'m').test(output),'GROUP_INCOMPLETE');
 assert(/^TARGET_COMPLETE cases=[1-9][0-9]*$/m.test(output),'TARGET_INCOMPLETE');
 const temp=fs.mkdtempSync(path.join(os.tmpdir(),'reload-check-')),dest=path.join(temp,'reload.json');
 run(example,[dest]);assert(fs.statSync(dest).size>0,'EXAMPLE_NO_FRESH_OUTPUT');const data=JSON.parse(fs.readFileSync(dest,'utf8'));
 for(const key of ['before','after']){assert(Array.isArray(data[key])&&data[key].length>0,'EXAMPLE_EVENT_LIST');for(const op of ['program','attribute','uniform','draw'])assert(data[key].some(x=>x?.op===op),'EXAMPLE_MISSING_'+op);}
 console.log('EXAMPLE_COMPLETE');
}
run('task_support/baseline.mjs');
