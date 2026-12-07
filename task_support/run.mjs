import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
import {pathToFileURL,fileURLToPath} from 'node:url';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const config=JSON.parse(fs.readFileSync(path.join(root,'task_support/contract.json'),'utf8'));
export async function runSuite(file, groups=config.groups) {
  assert.ok(fs.statSync(file).isFile(),'suite file is required');
  const cases=(await import(pathToFileURL(file).href+'?guard='+Math.random())).default;
  assert.ok(Array.isArray(cases)&&cases.length>0,'nonempty cases array required');
  const counts=Object.fromEntries(groups.map(g=>[g,0])),names=new Set();
  for(const c of cases){
    assert.ok(c&&groups.includes(c.group)&&typeof c.name==='string'&&c.name.length>0&&typeof c.run==='function','invalid case');
    assert.ok(!('skip' in c)&&!('todo' in c)&&!('only' in c),'skipped or filtered suite is not allowed');
    const key=c.group+':'+c.name;assert.ok(!names.has(key),'duplicate case');names.add(key);
    let n=0,active=true;
    try { await c.run((condition,message)=>{assert.ok(active,'late assertion');assert.equal(typeof condition,'boolean','check needs a boolean');assert.ok(condition,message||key);n++;}); }
    finally {active=false;}
    assert.ok(n>0,'case contains no assertion: '+key); counts[c.group]+=n;
  }
  for(const g of groups)assert.ok(counts[g]>=3,'group needs at least three assertions: '+g);
  return counts;
}
if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  try {
    const baseline=spawnSync(process.execPath,['task_support/baseline.mjs'],{cwd:root,encoding:'utf8'});
    process.stdout.write(baseline.stdout||'');process.stderr.write(baseline.stderr||'');
    assert.equal(baseline.status,0,'old production baseline failed');
    const counts=await runSuite(path.join(root,config.target));
    const temp=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-demo-'));
    try{
      const output=path.join(temp,'result.json');
      const example=spawnSync(process.execPath,[config.example,output],{cwd:root,encoding:'utf8',timeout:30000});
      process.stdout.write(example.stdout||'');process.stderr.write(example.stderr||'');
      assert.equal(example.status,0,'example failed');
      const result=JSON.parse(fs.readFileSync(output,'utf8'));
      assert.ok(Array.isArray(result[config.outputKey])&&result[config.outputKey].length>=2,'example needs two observations');
    }finally{fs.rmSync(temp,{recursive:true,force:true});}
    console.log(config.marker,JSON.stringify(counts));
  }catch(e){console.error(e.stack);process.exitCode=1;}
}
