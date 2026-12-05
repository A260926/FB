import {execFileSync,spawnSync} from 'node:child_process';
import {mkdtempSync,rmSync,existsSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join,resolve,dirname} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
process.chdir(resolve(dirname(fileURLToPath(import.meta.url)),'..'));
const work=mkdtempSync(join(tmpdir(),'parson-check-'));
const mode=process.argv[2];
try {
 if(!['baseline','target'].includes(mode)) throw Error('expected baseline or target');
 const exe=join(work,'normal');
 execFileSync('cc',['-std=c11','-Wall','-Wextra','-Werror','-DTASK_RUN','-I.','parson.c','task_support/fixtures/normal.c','-o',exe]);
 process.stdout.write(execFileSync(exe));
 const ast=JSON.parse(execFileSync('clang',['-std=c11','-I.','-Xclang','-ast-dump=json','-fsyntax-only','task_support/fixtures/stale.c'],{maxBuffer:32*1024*1024}));
 let calls=0; const walk=n=>{if(n.kind==='CallExpr')calls++;for(const c of n.inner??[])walk(c);}; walk(ast);
 assert.ok(calls>=8); console.log('CLANG_AST_OK calls='+calls);
 if(mode==='baseline') console.log('BASELINE_OK checker_present='+existsSync('tools/borrow-check.mjs'));
 else {
  assert.ok(existsSync('tools/borrow-check.mjs'),'missing checker');
  assert.ok(existsSync('tests/borrow-check.test.mjs'),'missing tests');
  const {cases,count}=await import('./check.mjs');
  await import('../tests/borrow-check.test.mjs');
  for(const group of ['graph','flow','diagnostics']){
   const selected=cases.filter(c=>c.group===group);assert.ok(selected.length,'empty group '+group);
   for(const c of selected){const before=count();await c.run();assert.ok(count()>before,'no checks '+c.name);}
  }
  for(const [file,status,code,line] of [['normal.c',0,null,0],['stale.c',1,'use-after-release',10],['attached.c',1,'attached-free',6]]){
   const r=spawnSync(process.execPath,['tools/borrow-check.mjs','task_support/fixtures/'+file],{encoding:'utf8'});
   assert.equal(r.status,status,r.stderr);
   const d=JSON.parse(r.stdout).diagnostics;assert.ok(Array.isArray(d));
   if(code){assert.equal(d.length,1);assert.equal(d[0].code,code);assert.equal(d[0].use.line,line);}
   else assert.equal(d.length,0);
  }
  console.log('BORROW_CHECK_TARGET_OK assertions='+count());
 }
} finally { rmSync(work,{recursive:true,force:true}); }
