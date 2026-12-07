import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import {spawnSync} from 'node:child_process';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
const cfg=JSON.parse(fs.readFileSync(new URL('./config.json',import.meta.url)));
if(process.argv[2]==='--worker'){
  const mod=await import(pathToFileURL(path.resolve(cfg.target)));
  assert.ok(Array.isArray(mod.cases)&&mod.cases.length>0,'export a nonempty cases array');
  const names=new Set(), counts={};
  for(const c of mod.cases){
    assert.ok(c&&cfg.groups.includes(c.group)&&typeof c.name==='string'&&c.name.length&&typeof c.run==='function','invalid case');
    assert.ok(!('skip' in c)&&!('todo' in c),'skip/todo forbidden');
    assert.ok(!names.has(c.group+':'+c.name),'duplicate case'); names.add(c.group+':'+c.name);
    let checks=0;
    const check=new Proxy({}, {get(_,k){assert.ok(['ok','equal','deepEqual','notEqual','throws','rejects','match','fail'].includes(k),'unsupported check');return (...args)=>{checks++;return assert[k](...args)}}});
    await c.run(check);
    assert.ok(checks>0,'case completed without assertions: '+c.name);
    counts[c.group]=(counts[c.group]||0)+checks;
  }
  for(const g of cfg.groups)assert.ok(counts[g]>0,'missing group '+g);
  fs.writeFileSync(process.argv[3],JSON.stringify({completed:true,counts}));
}else{
  assert.equal(process.argv[2],'target','usage: node task_support/run.mjs target');
  const scratch=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-contract-'));
  try{
    const report=path.join(scratch,'result.json');
    const r=spawnSync(process.execPath,[...cfg.nodeArgs,'task_support/run.mjs','--worker',report],{encoding:'utf8',timeout:20000,maxBuffer:2*1024*1024});
    process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
    assert.equal(r.status,0,'contract process failed or timed out');
    assert.ok(fs.existsSync(report),'contract process exited without completion');
    const j=JSON.parse(fs.readFileSync(report));assert.equal(j.completed,true);
    for(const g of cfg.groups)assert.ok(j.counts[g]>0,'missing assertions');
    const b=spawnSync(process.execPath,[...cfg.nodeArgs,'task_support/baseline.mjs'],{encoding:'utf8',timeout:10000});
    process.stdout.write(b.stdout||'');process.stderr.write(b.stderr||'');assert.equal(b.status,0,'baseline failed');
    console.log('TARGET_OK',JSON.stringify(j.counts));
  }finally{fs.rmSync(scratch,{recursive:true,force:true})}
}
