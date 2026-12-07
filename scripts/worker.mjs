import { fork } from 'node:child_process';
export function worker(relative,input){
 return new Promise((resolve,reject)=>{
  const child=fork(new URL(relative,import.meta.url),[],{execArgv:['--import',new URL('./register.mjs',import.meta.url).href],stdio:['ignore','ignore','pipe','ipc']});
  let answer,stderr='';let settled=false;
  const timer=setTimeout(()=>{child.kill();reject(new Error('worker timeout'))},10000);
  child.stderr.on('data',b=>{stderr+=b});
  child.once('message',message=>{answer=message});
  child.once('error',error=>{clearTimeout(timer);settled=true;reject(error)});
  child.once('exit',(code,signal)=>{
   clearTimeout(timer);if(settled)return;
   if(code!==0||signal||!answer?.ok)return reject(new Error(answer?.error||stderr||'worker exited without result'));
   resolve(answer);
  });
  child.send(input);
 });
}
