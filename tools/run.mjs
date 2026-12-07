import {fork} from 'node:child_process';
import {fileURLToPath} from 'node:url';
const mode=process.argv[2];
if(!['baseline','browser-baseline','target'].includes(mode))throw Error('Usage: node tools/run.mjs baseline|browser-baseline|target');
const worker=fork(fileURLToPath(new URL('./worker.mjs',import.meta.url)),[mode],{stdio:['ignore','inherit','inherit','ipc']});
let completed=false;
worker.on('message',row=>{if(row.complete===true&&row.mode===mode)completed=true;});
const timer=setTimeout(()=>worker.kill('SIGTERM'),45000);
worker.on('exit',(code,signal)=>{clearTimeout(timer);if(code!==0||signal||!completed){console.error('RUN_FAILED',JSON.stringify({code,signal,completed}));process.exitCode=1;}});
