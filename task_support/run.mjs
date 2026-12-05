import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import {readFileSync,rmSync,mkdirSync,statSync} from 'node:fs';
import {dirname,resolve} from 'node:path';
const root=resolve(dirname(fileURLToPath(import.meta.url)),'..');process.chdir(root);
function run(args){const r=spawnSync(process.execPath,args,{encoding:'utf8',timeout:90000});process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');assert(!r.error&&r.status===0,'child failed: '+args.join(' '));return r.stdout;}
if(process.argv[2]==='target'){
 assert(statSync('checks/prototypes.target.mjs').size>0,'missing tests');
 const log=run(['task_support/cases.mjs','checks/prototypes.target.mjs']);
 for(const group of ['graph','visibility','submission'])assert(new RegExp(`^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$`,'m').test(log),'missing completed group');
 assert(/^TARGET_COMPLETE cases=[1-9][0-9]*$/m.test(log),'missing completion');
 run(['task_support/api.mjs']);
 assert(statSync('examples/prototypes.mjs').size>0,'missing example');
 mkdirSync('.task-build',{recursive:true});const file='.task-build/prototypes.json';rmSync(file,{force:true});run(['examples/prototypes.mjs',file]);
 const data=JSON.parse(readFileSync(file));assert(data.frames.length>=3);
 for(const frame of data.frames){assert(frame.views.length>=2);for(const view of frame.views){assert(view.draws.length>0);for(const draw of view.draws){assert(draw.modelMatrix.length===16&&draw.modelMatrix.every(Number.isFinite));assert(Number.isInteger(draw.count)&&draw.count>0);}}}
 assert(JSON.stringify(data.frames[0])!==JSON.stringify(data.frames[1])&&JSON.stringify(data.frames[1])!==JSON.stringify(data.frames[2]));
 console.log('PROTOTYPES_DEMO_OK');
}
run(['task_support/baseline.mjs']);
