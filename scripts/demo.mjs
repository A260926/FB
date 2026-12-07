import {spawnSync} from 'node:child_process';
import {existsSync} from 'node:fs';
const target='tests/elapsed-axis.test.mjs';
if(!existsSync(target))throw new Error('Missing '+target);
for(const args of [['scripts/build.mjs'],['--test','--test-reporter=tap',target]]){
 const r=spawnSync(process.execPath,args,{encoding:'utf8'});
 process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
 if(r.status!==0)process.exit(r.status||1);
 if(args.includes('--test')){
  const total=Number(r.stdout.match(/# tests (\d+)/)?.[1]||0);
  const pass=Number(r.stdout.match(/# pass (\d+)/)?.[1]||0);
  if(total<5||pass!==total||!/# skipped 0\b/.test(r.stdout)||!/# todo 0\b/.test(r.stdout))throw new Error('Need at least five passing, non-skipped tests');
 }
}
