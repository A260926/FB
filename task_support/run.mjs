import {spawnSync} from 'node:child_process';
import {existsSync,statSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
process.chdir(fileURLToPath(new URL('..',import.meta.url)));
const mode=process.argv[2]||'baseline';
if(!['baseline','target'].includes(mode))throw new Error('Expected baseline or target');
function run(file,capture=false){
 const p=spawnSync(process.execPath,[file],{encoding:'utf8',timeout:60000,env:{...process.env,NODE_PATH:fileURLToPath(new URL('../vendor/runtime_modules',import.meta.url))},stdio:capture?'pipe':'inherit'});
 if(capture){process.stdout.write(p.stdout||'');process.stderr.write(p.stderr||'')}
 if(p.status!==0)process.exit(p.status||1);return p.stdout||'';
}
run('task_support/install.mjs');
if(mode==='baseline'){run('task_support/baseline.mjs')}else{
 if(!existsSync('test/export-resolution.mjs')||!statSync('test/export-resolution.mjs').size)throw new Error('Missing or empty export-resolution.mjs');
 const out=run('task_support/execute.mjs',true),lines=out.split(/\r?\n/);
 if(!lines.includes('TASK_SUITE_DONE'))throw new Error('Suite exited before completion');
 const records=lines.filter(s=>s.startsWith('TASK_CASE_DONE ')).map(s=>JSON.parse(s.slice(15)));
 for(const group of ['resolution','queries','incremental'])if(!records.some(r=>r.group===group&&r.checks>0))throw new Error('Missing completed group '+group);
}
