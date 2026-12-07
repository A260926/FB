import {build} from './build.mjs';
import {serve} from './server.mjs';
import {access,mkdtemp,rm} from 'node:fs/promises';
import {spawn} from 'node:child_process';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
const mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw Error('Use baseline or target');
if(mode==='target')await access('test/content-observation.mjs');
await build();
let chrome=process.env.CHROME_BIN;
if(!chrome)for(const name of ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/Applications/Chromium.app/Contents/MacOS/Chromium','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome']){try{await access(name);chrome=name;break;}catch{}}
if(!chrome)throw Error('Set CHROME_BIN to an installed Chrome/Chromium executable');
const profile=await mkdtemp(join(tmpdir(),'gridstack-content-'));
const {server,url}=await serve();
const proc=spawn(chrome,['--headless','--no-sandbox','--single-process','--no-zygote','--disable-gpu','--no-first-run','--no-default-browser-check','--disable-background-networking','--disable-component-update','--disable-sync','--disable-extensions','--disable-renderer-backgrounding','--disable-background-timer-throttling','--disable-backgrounding-occluded-windows','--disable-features=Translate,OptimizationHints','--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1',`--user-data-dir=${profile}`,'--remote-debugging-port=0','about:blank'],{stdio:['ignore','ignore','pipe']});
let ws;let serial=0;const pending=new Map();let startup='';
const watchdog=setTimeout(()=>{console.error('Browser check timeout');proc.kill('SIGKILL');process.exitCode=1;},45000);
try {
 const endpoint=await new Promise((ok,bad)=>{
  const timer=setTimeout(()=>bad(Error('Chrome debugging endpoint not available: '+startup.slice(-1000))),12000);
  proc.on('error',bad);proc.on('exit',code=>bad(Error(`Chrome exited ${code}: ${startup.slice(-1000)}`)));
  proc.stderr.on('data',chunk=>{startup+=chunk.toString();const m=startup.match(/DevTools listening on (ws:\/\/[^\s]+)/);if(m){clearTimeout(timer);ok(m[1]);}});
 });
 ws=new WebSocket(endpoint);
 await new Promise((ok,bad)=>{ws.addEventListener('open',ok,{once:true});ws.addEventListener('error',bad,{once:true});});
 const call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{const id=++serial;pending.set(id,{resolve,reject});ws.send(JSON.stringify({id,method,params,...(sessionId?{sessionId}:{})}));});
 let pageSession;const browserErrors=[];
 ws.addEventListener('message',async event=>{
  const msg=JSON.parse(event.data);
  if(msg.id){const p=pending.get(msg.id);if(p){pending.delete(msg.id);msg.error?p.reject(Error(JSON.stringify(msg.error))):p.resolve(msg.result);}return;}
  if(msg.method==='Runtime.exceptionThrown')browserErrors.push(msg.params.exceptionDetails.text+': '+(msg.params.exceptionDetails.exception?.description??''));
  if(msg.method==='Runtime.consoleAPICalled')for(const arg of msg.params.args??[])if(arg.value!==undefined)console.log('BROWSER',arg.value);
  if(msg.method==='Runtime.bindingCalled' && msg.params.name==='__taskMouseRequest'){
   const request=JSON.parse(msg.params.payload);let error;
   try{await call('Input.dispatchMouseEvent',request.event,pageSession);}catch(e){error=String(e);}
   await call('Runtime.evaluate',{expression:`globalThis.__mouseAnswers.get(${request.id})(${JSON.stringify(error??null)});globalThis.__mouseAnswers.delete(${request.id})`},pageSession);
  }
 });
 const target=await call('Target.createTarget',{url:'about:blank'});
 pageSession=(await call('Target.attachToTarget',{targetId:target.targetId,flatten:true})).sessionId;
 await call('Runtime.enable',{},pageSession);await call('Page.enable',{},pageSession);
 await call('Runtime.addBinding',{name:'__taskMouseRequest'},pageSession);
 await call('Page.navigate',{url:url+'/task_support/runner.html'},pageSession);
 for(let i=0;i<100;i++){
  const r=await call('Runtime.evaluate',{expression:'document.readyState',returnByValue:true},pageSession);
  if(r.result.value==='complete')break;
  await new Promise(r=>setTimeout(r,20));
 }
 await call('Runtime.evaluate',{expression:`globalThis.__mouseAnswers=new Map();globalThis.__mouseSerial=0;globalThis.taskMouse=event=>new Promise((ok,bad)=>{const id=++globalThis.__mouseSerial;globalThis.__mouseAnswers.set(id,error=>error?bad(Error(error)):ok());globalThis.__taskMouseRequest(JSON.stringify({id,event}));});`},pageSession);
 const result=await call('Runtime.evaluate',{expression:`import('/task_support/suite.mjs').then(m=>m.run(${JSON.stringify(mode)}))`,awaitPromise:true,returnByValue:true},pageSession);
 if(result.exceptionDetails)throw Error(result.exceptionDetails.exception?.description??JSON.stringify(result.exceptionDetails));
 if(browserErrors.length)throw Error(browserErrors.join('\n'));
 for(const r of result.result.value)console.log(`${mode.toUpperCase()}_${r.group.toUpperCase()}_PASS assertions=${r.assertions}`);
 console.log(`SUITE_COMPLETE mode=${mode} groups=${result.result.value.length}`);
} finally {
 clearTimeout(watchdog);ws?.close();proc.kill('SIGTERM');server.closeAllConnections();await new Promise(r=>server.close(r));
 await new Promise(r=>proc.exitCode!==null?r():proc.once('exit',r));
 await rm(profile,{recursive:true,force:true,maxRetries:3,retryDelay:100});
}
