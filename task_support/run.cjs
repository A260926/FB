'use strict';
const fs=require('node:fs'),cp=require('node:child_process'),path=require('node:path');
process.chdir(path.join(__dirname,'..'));
function run(file,args=[],required=[]){const r=cp.spawnSync(process.execPath,[file,...args],{encoding:'utf8',timeout:60000});
 process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
 if(r.error||r.status!==0||required.some(x=>!x.test(r.stdout||'')))throw Error('failed: '+file+' status='+r.status);
}
function checks(){if(!fs.existsSync('test/anchored-overlay.cjs')||!fs.statSync('test/anchored-overlay.cjs').size)throw Error('missing checks');
 run('task_support/check-worker.cjs',[],['frame','visibility','stacking'].map(g=>new RegExp('^GROUP '+g+' checks=[1-9][0-9]* COMPLETE$','m')).concat(/^CHECKS_COMPLETE$/m));}
const mode=process.argv[2]||'baseline';
if(mode==='baseline')run('task_support/baseline.cjs',[],[/^BASELINE_OK /m]);
else if(mode==='checks')checks();
else if(mode==='target'){
 fs.rmSync('.task-build',{recursive:true,force:true});fs.mkdirSync('.task-build');
 run('task_support/baseline.cjs',[],[/^BASELINE_OK /m]);
 run('task_support/consumer.cjs',[],[/^CONSUMER_OK /m]);checks();
 if(!fs.existsSync('examples/anchored-overlay.cjs')||!fs.statSync('examples/anchored-overlay.cjs').size)throw Error('missing example');
 run('examples/anchored-overlay.cjs',['--replay'],[/^ANCHOR_DEMO_OK$/m]);console.log('TARGET_COMPLETE');
}else throw Error('unknown mode');
