'use strict';
const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process');
const root=path.resolve(__dirname,'..'),target=process.argv[2]||'test/soft-wrap.test.cjs';
if(!fs.existsSync(path.join(root,target))){console.error('MISSING_TEST '+target);process.exit(2);}
const r=cp.spawnSync(process.execPath,['--require',path.join(__dirname,'assert-count.cjs'),'--test','--test-reporter=tap',target],{cwd:root,encoding:'utf8',timeout:60000});
const out=(r.stdout||'')+(r.stderr||'');process.stdout.write(out);
const value=k=>Number((out.match(new RegExp('^# '+k+' (\\d+)','m'))||[])[1]||0);
const assertions=[...out.matchAll(/ASSERT_CALLS (\d+)/g)].reduce((n,m)=>n+Number(m[1]),0);
if(r.status!==0||r.error||value('tests')<1||value('pass')<1||value('fail')||value('skipped')||value('cancelled')||!assertions){console.error('TEST_GUARD_FAILED');process.exit(1);}
console.log('TEST_GUARD_PASS assertions='+assertions);
