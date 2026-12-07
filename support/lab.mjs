import {resourceServer} from './server.mjs';
import {readFileSync,existsSync,mkdtempSync,rmSync} from 'node:fs';
import {resolve} from 'node:path';
import {tmpdir} from 'node:os';
import {spawn} from 'node:child_process';
export async function launch(){
 const chrome=process.env.CHROME_BIN||['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/google-chrome'].find(existsSync);if(!chrome)throw Error('Set CHROME_BIN to Chrome/Chromium');
 const env={release:'v1',offline:false,requests:[],held:new Map(),hold:false};
 const server=resourceServer(env);
 await new Promise((r,j)=>{server.once('error',j);server.listen(0,'127.0.0.1',r);});env.origin='http://127.0.0.1:'+server.address().port;
 const profile=mkdtempSync(resolve(tmpdir(),'toolbox-lab-'));const browser=spawn(chrome,['--headless','--no-sandbox','--single-process','--no-zygote','--disable-gpu','--disable-background-networking','--no-first-run','--user-data-dir='+profile,'--remote-debugging-pipe','about:blank'],{stdio:['ignore','ignore','pipe','pipe','pipe']});let seq=0,buffer='',stderr='';const pending=new Map();browser.stderr.on('data',b=>stderr+=b);browser.stdio[4].on('data',b=>{buffer+=b;let i;while((i=buffer.indexOf('\0'))>=0){const raw=buffer.slice(0,i);buffer=buffer.slice(i+1);if(!raw)continue;const m=JSON.parse(raw),p=pending.get(m.id);if(p){pending.delete(m.id);m.error?p.reject(Error(JSON.stringify(m.error))):p.resolve(m.result);}}});
 env.call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{const id=++seq;pending.set(id,{resolve,reject});browser.stdio[3].write(JSON.stringify({id,method,params,...(sessionId?{sessionId}:{})})+'\0');});
 env.until=async(fn)=>{for(let i=0;i<250;i++){const value=await fn();if(value)return value;await new Promise(r=>setTimeout(r,20));}throw Error('Condition did not settle');};
 env.newPage=async()=>{const {targetId}=await env.call('Target.createTarget',{url:'about:blank'});const {sessionId}=await env.call('Target.attachToTarget',{targetId,flatten:true});const page={targetId,sessionId};page.eval=async(expression)=>{const result=await env.call('Runtime.evaluate',{expression,awaitPromise:true,returnByValue:true},sessionId);if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));return result.result.value;};page.close=()=>env.call('Target.closeTarget',{targetId});await env.call('Page.navigate',{url:env.origin+'/'},sessionId);await env.until(()=>page.eval('!!window.ready'));await page.eval('window.ready');return page;};
 env.releaseHeld=release=>{const fn=env.held.get(release);if(!fn)throw Error('No held response '+release);env.held.delete(release);fn();};
 env.close=async()=>{for(const fn of env.held.values())fn();env.held.clear();try{await env.call('Browser.close');}finally{browser.kill();await new Promise(r=>browser.exitCode!==null?r():browser.once('exit',r));server.closeAllConnections();await new Promise(r=>server.close(r));rmSync(profile,{recursive:true,force:true});}};
 env.stderr=()=>stderr;return env;
}
