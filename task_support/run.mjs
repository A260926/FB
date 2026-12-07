import {spawnSync} from 'node:child_process';
import {existsSync,statSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
process.chdir(fileURLToPath(new URL('..',import.meta.url)));
const mode=process.argv[2]||'baseline';
if(!['baseline','target'].includes(mode))throw new Error('Expected baseline or target');
function run(file,capture=false){const p=spawnSync(process.execPath,[file],{encoding:'utf8',timeout:60000,stdio:capture?'pipe':'inherit'});if(capture){process.stdout.write(p.stdout||'');process.stderr.write(p.stderr||'')}if(p.status!==0)process.exit(p.status||1);return p.stdout||''}
run('task_support/install.mjs');
if(mode==='target'){
 if(!existsSync('test/multi-cursor.mjs')||!statSync('test/multi-cursor.mjs').size)throw new Error('Missing or empty multi-cursor.mjs');
 const out=run('task_support/execute.mjs',true);
 if(!out.split(/\r?\n/).includes('TASK_SUITE_DONE'))throw new Error('Suite exited before completion');
 for(const group of ['geometry','formatting','persistence']){
  const records=out.split(/\r?\n/).filter(s=>s.startsWith('TASK_CASE_DONE ')).map(s=>JSON.parse(s.slice(15)));
  if(!records.some(r=>r.group===group&&r.checks>0))throw new Error('Missing completed group '+group);
 }
}
run('task_support/baseline.mjs');
