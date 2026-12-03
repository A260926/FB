import {spawn} from 'node:child_process';
import {mkdtemp, rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import assert from 'node:assert/strict';
const chrome=process.env.CHROME_BIN || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const profile=await mkdtemp(join(tmpdir(),'fir-support-normal-'));
let server,browser,ws;
const pending=new Map();let seq=0;
const bounded=(promise,label)=>Promise.race([promise,new Promise((_,reject)=>{const timer=setTimeout(()=>reject(new Error('timeout: '+label)),45000);timer.unref()})]);
try{
 server=spawn('go',['run','-mod=vendor','./task_support/normalserver'],{cwd:process.cwd(),detached:true,env:process.env,stdio:['ignore','pipe','pipe']});
 let serverLog='';server.stderr.on('data',x=>serverLog+=x);
 const url=await bounded(new Promise((resolve,reject)=>{let buf='';server.stdout.on('data',x=>{buf+=x;const m=buf.match(/NORMAL_SERVER (http:\/\/[^\s]+)/);if(m)resolve(m[1])});server.on('error',reject);server.on('exit',code=>reject(new Error('server exited '+code+' '+serverLog)))}),'server');
 const response=await fetch(url+'/?theme=blue');const html=await response.text();assert.equal(response.status,200);assert.match(html,/<title>blue theme<\/title>/);assert.match(html,/id="value"/);
 browser=spawn(chrome,['--headless=new','--no-sandbox','--disable-dev-shm-usage','--disable-background-networking','--remote-debugging-port=0','--user-data-dir='+profile,'--no-first-run','--no-default-browser-check','--disable-gpu','about:blank'],{stdio:['ignore','ignore','pipe']});
 const browserURL=await bounded(new Promise((resolve,reject)=>{let buf='';browser.stderr.on('data',x=>{buf+=x;const m=buf.match(/DevTools listening on (ws:\/\/[^\s]+)/);if(m)resolve(m[1])});browser.on('error',reject);browser.on('exit',code=>reject(new Error('Chrome exited '+code+' '+buf)))}),'chrome');
 const origin='http://'+new URL(browserURL).host;
 const tab=await (await fetch(origin+'/json/new?about:blank',{method:'PUT'})).json();
 ws=new WebSocket(tab.webSocketDebuggerUrl);
 await bounded(new Promise((resolve,reject)=>{ws.addEventListener('open',resolve,{once:true});ws.addEventListener('error',reject,{once:true})}),'cdp');
 ws.addEventListener('message',event=>{const msg=JSON.parse(event.data);if(msg.id&&pending.has(msg.id)){const item=pending.get(msg.id);pending.delete(msg.id);msg.error?item.reject(new Error(JSON.stringify(msg.error))):item.resolve(msg.result)}});
 const cdp=(method,params={})=>bounded(new Promise((resolve,reject)=>{const id=++seq;pending.set(id,{resolve,reject});ws.send(JSON.stringify({id,method,params}))}),method);
 const evaluate=async expression=>{const result=await cdp('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});if(result.exceptionDetails)throw new Error(JSON.stringify(result.exceptionDetails));return result.result.value};
 const wait=async expression=>{const end=Date.now()+15000;while(Date.now()<end){if(await evaluate(expression))return;await new Promise(resolve=>setTimeout(resolve,25))}throw new Error('condition timeout: '+expression)};
 await cdp('Page.enable');await cdp('Runtime.enable');await cdp('Page.navigate',{url:url+'/?theme=blue'});
 await wait(`document.readyState==='complete' && window.Alpine && document.querySelector('#double')`);
 assert.equal(await evaluate('document.title'),'blue theme');assert.equal(await evaluate("document.querySelector('#value').textContent"),'3');
 await evaluate("window.originalOutside=document.querySelector('#outside');originalOutside.value='edited';document.querySelector('#double').click()");
 await wait("document.querySelector('#value').textContent==='14'");
 assert.equal(await evaluate("document.querySelector('#outside')===window.originalOutside && originalOutside.value==='edited'"),true);
 console.log('BASELINE_FIR_BROWSER_OK GET-theme=blue initial=3 event-double=14 outside-node=same outside-value=edited');
}finally{
 if(ws)ws.close();if(browser)browser.kill('SIGTERM');
 if(server){try{process.kill(-server.pid,'SIGTERM')}catch{}}
 await new Promise(resolve=>setTimeout(resolve,300));await rm(profile,{recursive:true,force:true});
}
