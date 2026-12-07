import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import {pathToFileURL} from 'node:url';
import {spawn} from 'node:child_process';
const entry=process.argv[2];
if(!entry||!fs.statSync(entry).isFile())throw Error('Required test file missing: '+entry);
const known=['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'];
const bin=process.env.CHROME_BIN||known.find(p=>fs.existsSync(p));
if(!bin)throw Error('Set CHROME_BIN to a local Chrome/Chromium executable');
const profile=fs.mkdtempSync(path.join(os.tmpdir(),'component-browser-'));
const child=spawn(bin,['--headless','--no-sandbox','--single-process','--no-zygote','--disable-dev-shm-usage','--disable-background-networking','--no-first-run','--allow-file-access-from-files','--remote-debugging-pipe','--user-data-dir='+profile],{stdio:['ignore','ignore','pipe','pipe','pipe']});
let next=0,buffer='',diagnostic='';const pending=new Map();
child.stderr.on('data',b=>{diagnostic=(diagnostic+b).slice(-5000);});
child.stdio[4].on('data',b=>{buffer+=b;let p;while((p=buffer.indexOf('\0'))>=0){const line=buffer.slice(0,p);buffer=buffer.slice(p+1);if(!line)continue;const m=JSON.parse(line);if(m.id){const f=pending.get(m.id);pending.delete(m.id);if(f)m.error?f.reject(Error(JSON.stringify(m.error))):f.resolve(m.result);}}});
function cdp(method,params={},sessionId){return new Promise((resolve,reject)=>{const id=++next;pending.set(id,{resolve,reject});child.stdio[3].write(JSON.stringify({id,method,params,...(sessionId?{sessionId}:{})})+'\0');});}
const timer=setTimeout(()=>{console.error('Browser timeout',diagnostic);child.kill('SIGKILL');process.exitCode=1;},25000);
child.on('error',e=>{for(const p of pending.values())p.reject(e);});
child.on('exit',code=>{for(const p of pending.values())p.reject(Error('Browser exited '+code+' '+diagnostic));});
try{
 const {targetId}=await cdp('Target.createTarget',{url:'about:blank'});
 const {sessionId}=await cdp('Target.attachToTarget',{targetId,flatten:true});
 await cdp('Emulation.setTimezoneOverride',{timezoneId:process.env.TEST_TZ||'America/New_York'},sessionId);
 await cdp('Page.enable',{},sessionId);
 await cdp('Page.navigate',{url:pathToFileURL(path.resolve('support/blank.html')).href},sessionId);
 // Runtime evaluation retries only the initial navigation context teardown.
 let result;
 for(let attempt=0;attempt<5;attempt++){
  try{result=await cdp('Runtime.evaluate',{expression:`(async()=>{while(document.readyState!=='complete')await new Promise(r=>setTimeout(r,10));const messages=[];let count=0;function check(value,message){if(!value)throw Error(message);count++;messages.push('CHECK '+message);}const test=await import(${JSON.stringify(pathToFileURL(path.resolve(entry)).href)});if(typeof test.run!=='function')throw Error('Test must export run(check)');await test.run(check);if(count<10)throw Error('Too few assertions: '+count);return {count,messages};})()`,awaitPromise:true,returnByValue:true},sessionId);break;}
  catch(e){if(attempt===4||!String(e).includes('context'))throw e;await new Promise(r=>setTimeout(r,30));}
 }
 if(result.exceptionDetails)throw Error(result.exceptionDetails.exception?.description||JSON.stringify(result.exceptionDetails));
 const value=result.result.value;if(!value)throw Error('No browser assertions returned');
 console.log(value.messages.join('\n'));console.log('BROWSER_ASSERTIONS_OK '+value.count);
}catch(e){console.error(e.stack);process.exitCode=1;}
finally{clearTimeout(timer);child.kill();await new Promise(r=>child.once('close',r));fs.rmSync(profile,{recursive:true,force:true});}
