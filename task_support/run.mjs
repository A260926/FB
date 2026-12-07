import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {spawn} from 'node:child_process';
import {serve,root} from './serve.mjs';
const mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw new Error('usage: node task_support/run.mjs baseline|target');
if(mode==='target'&&!fs.existsSync(path.resolve(root,'test/ime-multicursor.mjs')))throw new Error('missing required test/ime-multicursor.mjs');
const profile=fs.mkdtempSync(path.join(os.tmpdir(),'tree-browser-'));
const browser=process.env.CHROME_BIN||['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].find(fs.existsSync);
if(!browser)throw new Error('Set CHROME_BIN to a Chrome/Chromium executable');
console.error('Starting editor replay');
const {server,url}=await serve();
console.error('Serving '+url);
const child=spawn(browser,['--headless=new','--single-process','--no-zygote','--no-sandbox','--disable-gpu','--disable-background-networking','--disable-extensions','--no-first-run','--remote-debugging-port=0','--user-data-dir='+profile,'--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE localhost, EXCLUDE 127.0.0.1','about:blank'],{stdio:['ignore','ignore','pipe']});
let ws;
const timeout=setTimeout(()=>{child.kill('SIGKILL');process.exitCode=1;},30000);
try {
 console.error('Starting browser');
 const endpoint=await new Promise((resolve,reject)=>{let err='';child.stderr.on('data',d=>{err+=d;const m=err.match(/DevTools listening on (ws:\/\/[^\s]+)/);if(m)resolve(m[1]);});child.on('error',reject);child.on('exit',(c,signal)=>reject(new Error('Browser exited '+c+' '+signal+' '+err)));});
 console.error('Browser connected '+endpoint);
 const targets=await (await fetch(endpoint.replace('ws:','http:').replace(/\/devtools\/browser\/.*/,'/json/list'))).json();
 ws=new WebSocket(targets.find(t=>t.type==='page').webSocketDebuggerUrl);
 await new Promise((r,j)=>{ws.onopen=r;ws.onerror=j;});
 let id=0;const pending=new Map();
 ws.onclose=()=>{for(const p of pending.values())p.reject(new Error('Browser connection closed'));pending.clear();};
 const call=(method,params={})=>new Promise((resolve,reject)=>{const n=++id;pending.set(n,{resolve,reject});ws.send(JSON.stringify({id:n,method,params}));});
 ws.onmessage=({data})=>{const msg=JSON.parse(data);if(msg.id){const p=pending.get(msg.id);pending.delete(msg.id);msg.error?p.reject(new Error(JSON.stringify(msg.error))):p.resolve(msg.result);}else if(msg.method==='Fetch.requestPaused'){const p=msg.params;const allowed=p.request.url.startsWith(url+'/');call(allowed?'Fetch.continueRequest':'Fetch.failRequest',allowed?{requestId:p.requestId}:{requestId:p.requestId,errorReason:'BlockedByClient'}).catch(()=>{});}};
 await call('Fetch.enable',{patterns:[{urlPattern:'*'}]});
 await call('Runtime.enable');await call('Page.enable');
 await call('Page.navigate',{url:url+'/task_support/harness.html?mode='+mode});
 let encoded;
 for(let i=0;i<250;i++){
  const r=await call('Runtime.evaluate',{expression:'document.body && document.body.dataset.taskResult || null',returnByValue:true});
  if(r.result.value){encoded=r.result.value;break;}
  await new Promise(r=>setTimeout(r,40));
 }
 if(!encoded)throw new Error('no completed editor assertion report');
 const result=JSON.parse(Buffer.from(encoded,'base64').toString('utf8'));
 console.log(JSON.stringify(result,null,2));
 if(result.phase!=='complete'||result.mode!==mode||!(result.passed>0)||!(result.assertions>0))throw new Error('editor assertions failed');
 for(const mark of result.markers)console.log(mark);

} finally {clearTimeout(timeout);if(ws)ws.close();if(child.exitCode===null&&child.signalCode===null){const done=new Promise(r=>child.once('exit',r));child.kill('SIGKILL');await done;}server.closeAllConnections();await new Promise(r=>server.close(r));fs.rmSync(profile,{recursive:true,force:true});}
