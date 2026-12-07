import fs from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
import {spawn} from 'node:child_process';
import strict from 'node:assert/strict';
const groups=['overlap','identity','selection','persistence'];
const worker=process.argv[2]==='--worker';
const file=path.resolve(process.argv[worker?3:2]??'tests/highlight-owners.mjs');
if (!worker) {
  if (!fs.statSync(file,{throwIfNoEntry:false})?.isFile() || !fs.readFileSync(file,'utf8').trim()) throw Error('Missing or empty contract module');
  const child=spawn(process.execPath,[process.argv[1],'--worker',file],{stdio:['ignore','inherit','inherit','ipc']});
  let report;
  child.on('message',m=>{report=m;});
  const timer=setTimeout(()=>child.kill('SIGKILL'),15000);
  child.on('exit',code=>{clearTimeout(timer);if(code!==0||report?.ok!==true||groups.some(g=>!report.counts?.[g]))process.exitCode=1;});
} else {
  const counts={}, work=[];
  const {default:contract}=await import(pathToFileURL(file));
  if(typeof contract!=='function')throw Error('Default export must be a contract function');
  await contract({caseOf(name,fn){
    if(!groups.includes(name)||name in counts||typeof fn!=='function')throw Error('Invalid, duplicate or skipped case');
    counts[name]=0;
    const wrap=fn=> (...args)=>{const value=fn(...args); counts[name]++;return value;};
    const assert=new Proxy(wrap(strict),{get(_,prop){const v=strict[prop];return typeof v==='function'?wrap(v):v;}});
    work.push(Promise.resolve().then(()=>fn(assert)));
  }});
  await Promise.all(work);
  if(groups.some(g=>!counts[g]))throw Error('Every required group must execute an assertion');
  process.send({ok:true,counts});
  console.log('CONTRACTS_OK '+JSON.stringify(counts));
}
