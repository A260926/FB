import fs from 'node:fs';import path from 'node:path';import {spawn} from 'node:child_process';import {fileURLToPath} from 'node:url';import {randomUUID} from 'node:crypto';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..'),mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw Error('usage: node tools/run.mjs baseline|target');
const output=path.join(root,'artifacts',mode);fs.rmSync(output,{recursive:true,force:true});fs.mkdirSync(output,{recursive:true});
const required=['tests/baseline.test.js',...(mode==='target'?['components.js','tests/components.test.js','examples/recursive.js']:[])];
for(const rel of required){const file=path.join(root,rel);if(!fs.existsSync(file)||!fs.statSync(file).isFile()||!fs.readFileSync(file,'utf8').trim())throw Error('missing/empty '+rel)}
const nonce=randomUUID();const child=spawn(process.execPath,[path.join(root,'tools/worker.mjs'),mode,nonce],{cwd:root,stdio:'inherit'});
const timer=setTimeout(()=>child.kill('SIGKILL'),15000);const result=await new Promise((resolve,reject)=>{child.once('error',reject);child.once('close',(code,signal)=>resolve({code,signal}))});clearTimeout(timer);
const file=path.join(output,'report.json');if(result.code!==0||!fs.existsSync(file))throw Error('worker incomplete: '+JSON.stringify(result));
const report=JSON.parse(fs.readFileSync(file));if(report.nonce!==nonce||report.ok!==true||report.assertions<1||report.groups.length!==(mode==='target'?4:1))throw Error('invalid report '+JSON.stringify(report));
console.log('DOM_PASS '+mode+' assertions='+report.assertions+' groups='+report.groups.map(x=>x.name).join(','));
