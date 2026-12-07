const fs=require('node:fs');
const {spawnSync}=require('node:child_process');
const path=require('node:path');
process.chdir(path.resolve(__dirname,'..'));
const mode=process.argv[2];
if(mode==='baseline') {
 const r=spawnSync(process.execPath,['task_support/baseline.cjs'],{stdio:'inherit'});
 process.exit(r.status??1);
}
if(mode!=='target')throw new Error('use baseline or target');
const file='test/width-policy.test.cjs';
if(!fs.existsSync(file)||!fs.readFileSync(file,'utf8').trim())throw new Error('missing nonempty '+file);
const r=spawnSync(process.execPath,['--test','--test-reporter=tap',file],{encoding:'utf8'});
process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
if(r.status!==0)process.exit(r.status??1);
if(!/#[ ]+tests [1-9]/.test(r.stdout))throw new Error('no tests executed');
for(const name of ['width_table','layout_refresh','screen_isolation','cursor_resize'])
 if(!r.stdout.includes('ok ')||!r.stdout.includes(name))throw new Error('missing test group '+name);
