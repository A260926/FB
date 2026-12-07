import {fork} from 'node:child_process';
import {existsSync} from 'node:fs';
import {fileURLToPath,pathToFileURL} from 'node:url';
import {randomUUID} from 'node:crypto';
import native from 'node:assert/strict';
const target=fileURLToPath(new URL('../test/selector-contracts.mjs',import.meta.url));
const groups=['selection','mixed','switching','errors'];
if(process.argv.includes('--child')) {
  try {
    if(!existsSync(target))throw Error('Missing target: '+target);
    const {default:cases}=await import(pathToFileURL(target));
    if(!Array.isArray(cases)||cases.length!==groups.length)throw Error('Export one case per required group');
    for(const name of groups) {
      const matches=cases.filter(x=>x?.name===name);
      if(matches.length!==1)throw Error('Missing/duplicate group: '+name);
      const c=matches[0];if(c.skip||c.todo||typeof c.run!=='function')throw Error('Skipped or empty group: '+name);
      let count=0;const wrappers=new Map();
      const counted=new Proxy(native,{apply(fn,self,args){count++;return Reflect.apply(fn,self,args);},get(fn,key){const v=fn[key];if(typeof v!=='function')return v;if(!wrappers.has(key))wrappers.set(key,(...args)=>{count++;return Reflect.apply(v,fn,args);});return wrappers.get(key);}});
      await c.run(counted);
      if(count===0)throw Error('No assertions: '+name);
      console.log('PASS',name,'assertions='+count);
    }
    process.send?.({complete:process.env.TASK_RUN_NONCE,groups});
  } catch(e) {console.error(e.stack||e);process.exitCode=1;}
} else {
  const nonce=randomUUID();let complete=false;
  const child=fork(fileURLToPath(import.meta.url),['--child'],{execArgv:['--import',fileURLToPath(new URL('./register.mjs',import.meta.url))],env:{...process.env,TASK_RUN_NONCE:nonce},stdio:['ignore','inherit','inherit','ipc']});
  const timer=setTimeout(()=>{console.error('Contract timeout');child.kill('SIGKILL');},30000);
  child.on('message',m=>{if(m?.complete===nonce&&JSON.stringify(m.groups)===JSON.stringify(groups))complete=true;});
  child.on('error',e=>{console.error(e);process.exitCode=1;});
  child.on('exit',(code,signal)=>{clearTimeout(timer);if(code!==0||signal||!complete){console.error('Target did not complete all assertion groups');process.exitCode=1;}});
}
