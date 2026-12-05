const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process');
const root=path.resolve(__dirname,'..'),entry=path.join(root,'test/portal.cjs');
if(!fs.existsSync(entry)||!fs.statSync(entry).size)throw Error('Missing nonempty test/portal.cjs');
const r=cp.spawnSync(process.execPath,['--test','--test-reporter=tap',entry],{cwd:root,encoding:'utf8'});
process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
const number=k=>{const m=(r.stdout||'').match(new RegExp('^# '+k+' (\\d+)$','m'));return m?Number(m[1]):-1};
if(r.status!==0||number('tests')<3||number('pass')!==number('tests')||['fail','cancelled','skipped','todo'].some(k=>number(k)!==0))process.exit(1);
