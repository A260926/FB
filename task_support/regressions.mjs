import {fork} from 'node:child_process';import {fileURLToPath} from 'node:url';
const file=process.argv[2]||'tests/plan.test.mjs';
const child=fork(fileURLToPath(new URL('./regression-child.mjs',import.meta.url)),[file],{stdio:['ignore','inherit','inherit','ipc']});let done=null;child.on('message',m=>{if(m?.done)done=m;});
const timer=setTimeout(()=>child.kill('SIGKILL'),20000);
const code=await new Promise(r=>{child.on('error',()=>r(-1));child.on('exit',r);});clearTimeout(timer);
if(code!==0||!done||done.groups<3||done.checks<9)throw new Error('regressions incomplete or failed');
console.log('REGRESSIONS PASS groups='+done.groups+' checks='+done.checks);
