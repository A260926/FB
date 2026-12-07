import {existsSync} from 'node:fs';
import {spawnSync} from 'node:child_process';
const baseline=process.argv[2]==='baseline';
const target=new URL('../test/workbench.test.mjs',import.meta.url);
const demo=new URL('../demo/context.mjs',import.meta.url);
if(!baseline){
 if(!existsSync(target))throw new Error('Required test file missing: test/workbench.test.mjs');
 if(!existsSync(demo))throw new Error('Required demo missing: demo/context.mjs');
}
function run(args,marker){
 const r=spawnSync(process.execPath,['--permission','--allow-fs-read=.','--import','./task_support/register.mjs',...args],{encoding:'utf8',timeout:20000,maxBuffer:4*1024*1024});
 process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
 if(r.error)throw r.error;
 if(r.status!==0)process.exit(r.status||1);
 if(marker&&!r.stdout.includes(marker))throw new Error('Missing demo assertion marker: '+marker);
}
run(['--test-isolation=none','--test','test/baseline.test.mjs',...(baseline?[]:['test/workbench.test.mjs'])]);
run([baseline?'demo/existing.mjs':'demo/context.mjs'],baseline?'ETA_EXISTING_DEMO':'ETA_CONTEXT_DEMO');
