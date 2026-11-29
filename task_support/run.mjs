import fs from 'node:fs';import os from 'node:os';import path from 'node:path';import cp from 'node:child_process';import assert from 'node:assert/strict';import {fileURLToPath} from 'node:url';
process.chdir(fileURLToPath(new URL('..',import.meta.url)));const mode=process.argv[2]??'baseline';assert(['baseline','target'].includes(mode));
function run(file,args=[]){const r=cp.spawnSync(process.execPath,[...process.execArgv,file,...args],{encoding:'utf8',timeout:240000});process.stdout.write(r.stdout??'');process.stderr.write(r.stderr??'');assert(!r.error&&r.status===0,`ENTRY_FAILED ${file} status=${r.status}`);return r.stdout;}
if(mode==='target'){
 const target='test/depth-sort.target.mjs',example='examples/depth-sorted-instances.mjs',production='examples/jsm/gpgpu/DepthSortedInstances.js';
 assert(fs.existsSync(production)&&fs.statSync(production).size>0,'MISSING_PRODUCTION_SOURCE');assert(fs.statSync(target).size>0,'EMPTY_TARGET');assert(fs.statSync(example).size>0,'EMPTY_EXAMPLE');
 run('task_support/scheduler-selftest.mjs');run('task_support/api-consumer.mjs');
 const output=run('task_support/cases.mjs',[target]);
 for(const g of ['rank','scan','render'])assert(new RegExp(`^GROUP ${g} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$`,'m').test(output),'GROUP_INCOMPLETE');
 assert(/^TARGET_COMPLETE cases=[1-9][0-9]*$/m.test(output),'TARGET_INCOMPLETE');
 const dir=fs.mkdtempSync(path.join(os.tmpdir(),'depth-sort-')),dest=path.join(dir,'sort.json');run(example,[dest]);assert(fs.statSync(dest).size>0,'EXAMPLE_NO_FRESH_OUTPUT');const data=JSON.parse(fs.readFileSync(dest,'utf8'));
 assert(Array.isArray(data.order)&&data.order.length>=2&&new Set(data.order).size===data.order.length&&data.order.every(x=>Number.isInteger(x)&&x>=0&&x<data.order.length),'EXAMPLE_ORDER');
 assert(Array.isArray(data.shaders)&&data.shaders.length>0&&data.shaders.every(x=>typeof x==='string'&&x.includes('@compute')),'EXAMPLE_COMPUTE_SOURCE');
 assert(typeof data.vertexShader==='string'&&data.vertexShader.includes('@vertex')&&/array\s*<\s*u32\b/.test(data.vertexShader),'EXAMPLE_VERTEX_SOURCE');console.log('EXAMPLE_COMPLETE');
}
run('task_support/baseline.mjs');
