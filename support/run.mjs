import { existsSync, writeFileSync, unlinkSync, mkdtempSync, rmSync } from 'node:fs';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { tmpdir } from 'node:os';
import { spawn } from 'node:child_process';
const mode=process.argv[2];
if(!['baseline','target','native'].includes(mode)) throw Error('use baseline or target');
const file=mode==='baseline'?'support/baseline.mjs':mode==='native'?'support/native-capture.mjs':'test/continuous-transform.mjs';
if(!existsSync(file)) throw Error('Required test file missing: '+file);
const chrome=process.env.CHROME_BIN || ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/google-chrome'].find(existsSync);
if(!chrome) throw Error('Set CHROME_BIN to a local Chrome/Chromium executable');
const page=resolve('support/.run.html'),profile=mkdtempSync(resolve(tmpdir(),'workbench-browser-'));
const groups=mode==='target'?['geometry','replacement','capture','lifetime']:['baseline'];
writeFileSync(page,`<!doctype html><meta charset="utf-8"><body><pre id="result">PENDING</pre><script type="module">
try {await new Promise((resolve,reject)=>{const s=document.createElement('script');s.src='../hammer.js';s.onload=resolve;s.onerror=reject;document.head.append(s);});const mod=await import(${JSON.stringify(pathToFileURL(resolve(file)).href)});const groups=${JSON.stringify(groups)};const lines=[];
for(const group of groups){let n=0;const check=(ok,label)=>{n++;if(!ok)throw Error(group+': '+label);};if(typeof mod.cases?.[group]!=='function')throw Error('Missing case '+group);await mod.cases[group](check);if(n<2)throw Error('Too few assertions '+group);lines.push(group+':'+n);}
document.querySelector('#result').textContent='BROWSER_ASSERTIONS_PASS '+lines.join(' ');document.querySelector('#result').dataset.status='pass';
}catch(e){document.querySelector('#result').textContent=e.stack||String(e);document.querySelector('#result').dataset.status='fail';}
</script>`);
const browser=spawn(chrome,['--headless','--no-sandbox','--single-process','--no-zygote','--disable-gpu','--disable-background-networking','--no-first-run','--allow-file-access-from-files',`--user-data-dir=${profile}`,'--remote-debugging-pipe','about:blank'],{stdio:['ignore','ignore','pipe','pipe','pipe']});
let seq=0,buffer='',stderr='';const pending=new Map();
browser.stderr.on('data',b=>{stderr+=b.toString();});
browser.stdio[4].on('data',b=>{buffer+=b.toString();let i;while((i=buffer.indexOf('\0'))>=0){const raw=buffer.slice(0,i);buffer=buffer.slice(i+1);if(!raw)continue;const msg=JSON.parse(raw);const p=pending.get(msg.id);if(p){pending.delete(msg.id);msg.error?p.reject(Error(JSON.stringify(msg.error))):p.resolve(msg.result);}}});
const call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{const id=++seq;pending.set(id,{resolve,reject});browser.stdio[3].write(JSON.stringify({id,method,params,...(sessionId?{sessionId}:{})})+'\0');});
const deadline=setTimeout(()=>{console.error('Browser timeout',stderr);browser.kill('SIGKILL');process.exitCode=1;},20000);
try{
 const {targetId}=await call('Target.createTarget',{url:'about:blank'});
 const {sessionId}=await call('Target.attachToTarget',{targetId,flatten:true});
 await call('Page.enable',{},sessionId);await call('Page.navigate',{url:pathToFileURL(page).href},sessionId);
 let result,nativeSent=false;
 for(let i=0;i<300;i++){
  result=await call('Runtime.evaluate',{expression:'JSON.stringify({status:document.querySelector("#result")?.dataset.status,text:document.querySelector("#result")?.textContent})',returnByValue:true},sessionId);
  const data=JSON.parse(result.result.value||'{}');
  if(mode==='native'&&!nativeSent){const ready=await call('Runtime.evaluate',{expression:'!!globalThis.nativeReady',returnByValue:true},sessionId);if(ready.result.value){nativeSent=true;
   await call('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x:30,y:30,id:1}]},sessionId);
   await call('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[{x:250,y:30,id:1}]},sessionId);
   await call('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]},sessionId);
  }}
  if(data.status){console.log(data.text);if(data.status!=='pass')process.exitCode=1;break;}
  if(i===299)throw Error('Browser did not settle');await new Promise(r=>setTimeout(r,25));
 }
 await call('Browser.close');
}catch(e){console.error(e.stack||e,stderr);process.exitCode=1;}finally{
 clearTimeout(deadline);browser.kill();await new Promise(r=>browser.exitCode!==null?r():browser.once('exit',r));unlinkSync(page);rmSync(profile,{recursive:true,force:true});
}
