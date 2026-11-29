import fs from 'node:fs';import path from 'node:path';import assert from 'node:assert/strict';import {spawnSync} from 'node:child_process';import {fileURLToPath} from 'node:url';
process.chdir(path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..'));const mode=process.argv[2]||'baseline';assert(['baseline','target'].includes(mode));
function run(file,args=[],required=[]){const p=spawnSync(process.execPath,[file,...args],{encoding:'utf8',timeout:100000});process.stdout.write(p.stdout||'');process.stderr.write(p.stderr||'');assert(!p.error&&p.status===0,file+' must complete successfully');for(const re of required)assert(re.test(p.stdout),'missing completion marker '+re);}
if(mode==='target'){
 for(const f of ['src/renderers/common/LODView.js','test/lod-view.test.mjs','examples/lod-views.mjs'])assert(fs.statSync(f).size>0,'missing/empty '+f);
 fs.rmSync('.task-output',{recursive:true,force:true});fs.mkdirSync('.task-output');
 run('task_support/consumer.mjs',[],[/^PRODUCTION_API_OK /m]);
 run('task_support/test-runner.mjs',['test/lod-view.test.mjs'],[/^GROUP projection cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$/m,/^GROUP history cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$/m,/^GROUP collection cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$/m,/^TESTS_COMPLETE cases=[1-9][0-9]*$/m]);
 run('examples/lod-views.mjs',['.task-output/views.json']);const j=JSON.parse(fs.readFileSync('.task-output/views.json','utf8'));
 assert.deepEqual(j,{views:[['high'],['low']],fallback:['high'],oldFrame:['low'],nextFrame:['replacement']});console.log('EXAMPLE_OK actual_render_list_resources');
}
run('task_support/baseline.mjs',[],[/^BASELINE_LEGACY_OK /m]);if(mode==='target')console.log('TARGET_COMPLETE');
