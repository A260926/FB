import {existsSync,mkdtempSync,rmSync} from 'node:fs';
import {resolve} from 'node:path';
import {tmpdir} from 'node:os';
import {spawn} from 'node:child_process';
import {serve} from './server.mjs';
const mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw Error('use baseline or target');
const file=mode==='baseline'?'support/baseline.mjs':'test/live-anchor.mjs';
if(!existsSync(file))throw Error('Required test file missing: '+file);
const chrome=process.env.CHROME_BIN||['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/google-chrome'].find(existsSync);
if(!chrome)throw Error('Set CHROME_BIN to local Chrome/Chromium');
const {server,origin}=await serve(),profile=mkdtempSync(resolve(tmpdir(),'workbench-browser-'));
const browser=spawn(chrome,['--headless','--no-sandbox','--single-process','--no-zygote','--disable-gpu','--disable-background-networking','--no-first-run','--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1',`--user-data-dir=${profile}`,'--remote-debugging-pipe','about:blank'],{stdio:['ignore','ignore','pipe','pipe','pipe']});
let seq=0,buffer='',stderr='';const pending=new Map();
browser.stderr.on('data',b=>{stderr+=b.toString()});browser.on('error',e=>{for(const p of pending.values())p.reject(e)});
browser.stdio[4].on('data',b=>{buffer+=b.toString();let i;while((i=buffer.indexOf('\0'))>=0){const raw=buffer.slice(0,i);buffer=buffer.slice(i+1);if(!raw)continue;const m=JSON.parse(raw),p=pending.get(m.id);if(m.method==='Runtime.bindingCalled'&&m.params.name==='nativeInput'){handleInput(m).catch(e=>{console.error(e);process.exitCode=1});}if(p){pending.delete(m.id);m.error?p.reject(Error(JSON.stringify(m.error))):p.resolve(m.result)}}});
const call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{const id=++seq;pending.set(id,{resolve,reject});browser.stdio[3].write(JSON.stringify({id,method,params,...(sessionId?{sessionId}:{})})+'\0')});
async function handleInput(event){const v=JSON.parse(event.params.payload),sessionId=event.sessionId;try{for(const type of ['mouseMoved','mousePressed','mouseReleased'])await call('Input.dispatchMouseEvent',{type,x:v.x,y:v.y,button:type==='mouseMoved'?'none':'left',clickCount:type==='mouseMoved'?0:1},sessionId);await call('Runtime.evaluate',{expression:`window.__inputReplies.get(${v.id}).resolve();window.__inputReplies.delete(${v.id})`},sessionId)}catch(e){await call('Runtime.evaluate',{expression:`window.__inputReplies.get(${v.id}).reject(new Error(${JSON.stringify(e.message)}))`},sessionId)}}
const timeout=setTimeout(()=>{console.error('Browser timeout',stderr);browser.kill('SIGKILL');server.close();process.exit(1)},25000);
try{
 const {targetId}=await call('Target.createTarget',{url:'about:blank'}),{sessionId}=await call('Target.attachToTarget',{targetId,flatten:true});
 await call('Page.enable',{},sessionId);await call('Runtime.enable',{},sessionId);await call('Runtime.addBinding',{name:'nativeInput'},sessionId);await call('Emulation.setDeviceMetricsOverride',{width:1000,height:800,deviceScaleFactor:1,mobile:false},sessionId);await call('Page.navigate',{url:origin+'/support/harness.html?mode='+mode},sessionId);
 for(let i=0;i<600;i++){
  const r=await call('Runtime.evaluate',{expression:'JSON.stringify({status:document.querySelector("#result")?.dataset.status,text:document.querySelector("#result")?.textContent})',returnByValue:true},sessionId),data=JSON.parse(r.result?.value||'{}');
  if(data.status){console.log(data.text);if(data.status!=='pass')process.exitCode=1;break}if(i===599)throw Error('Browser did not settle');await new Promise(r=>setTimeout(r,25));
 }
 await call('Browser.close');
}catch(e){console.error(e.stack||e,stderr);process.exitCode=1}finally{
 clearTimeout(timeout);browser.kill();await new Promise(r=>browser.exitCode!==null||browser.signalCode!==null?r():browser.once('exit',r));await new Promise(r=>server.close(r));rmSync(profile,{recursive:true,force:true});
}
