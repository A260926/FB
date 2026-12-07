import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {spawn} from 'node:child_process';
import {serve,root} from './serve.mjs';
const test=process.argv[2];
if(!test||!fs.existsSync(path.resolve(root,test)))throw new Error('Required browser test file missing: '+test);
const profile=fs.mkdtempSync(path.join(os.tmpdir(),'dialog-browser-'));
const browser=process.env.CHROME_BIN||['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].find(fs.existsSync);
if(!browser)throw new Error('Set CHROME_BIN to a Chrome/Chromium executable');
console.error('Serving unchanged TypeScript through Node type stripping');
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
 await call('Runtime.addBinding',{name:'nativePress'});
 const oldHandler=ws.onmessage;
 ws.onmessage=async event=>{
  oldHandler(event);
  const m=JSON.parse(event.data);
  if(m.method==='Runtime.bindingCalled'&&m.params.name==='nativePress'){
   const {key,token}=JSON.parse(m.params.payload);const shift=key==='Shift+Tab';const actual=shift?'Tab':key;
   const vk=actual==='Tab'?9:actual==='Escape'?27:13;
   try{await call('Input.dispatchKeyEvent',{type:'keyDown',key:actual,code:actual,windowsVirtualKeyCode:vk,modifiers:shift?8:0});
    await call('Input.dispatchKeyEvent',{type:'keyUp',key:actual,code:actual,windowsVirtualKeyCode:vk,modifiers:shift?8:0});
    await call('Runtime.evaluate',{expression:`window.keyDone.get(${token})();window.keyDone.delete(${token})`});
   }catch(e){if(child.exitCode===null&&child.signalCode===null)console.error(e);}
  }
 };
 await call('Page.navigate',{url});
 let ready=false;
 for(let i=0;i<150;i++){const r=await call('Runtime.evaluate',{expression:`location.href===${JSON.stringify(url+'/')} && window.demoReady===true`,returnByValue:true});if(r.result.value){ready=true;break;}await new Promise(r=>setTimeout(r,50));}
 if(!ready){const r=await call('Runtime.evaluate',{expression:'document.body.innerText',returnByValue:true});throw new Error('Demo not ready: '+r.result.value);}
 await call('Runtime.evaluate',{expression:`window.keyDone=new Map();window.keyToken=0;window.press=key=>new Promise(resolve=>{const token=++window.keyToken;window.keyDone.set(token,resolve);window.nativePress(JSON.stringify({key,token}));});`});
 const result=await call('Runtime.evaluate' ,{expression:`import(${JSON.stringify(url+'/'+test)}).then(m=>m.default())`,awaitPromise:true,returnByValue:true});
 if(result.exceptionDetails){const diag=await call('Runtime.evaluate',{expression:'JSON.stringify({url:location.href,state:window.snapshot?.(),height:document.querySelector("#tree")?.clientHeight,html:document.querySelector("#tree")?.outerHTML.slice(0,2000)})',returnByValue:true});throw new Error(JSON.stringify({exception:result.exceptionDetails,diagnostic:diag}));}
 console.log(JSON.stringify(result.result.value,null,2));
} finally {clearTimeout(timeout);if(ws)ws.close();if(child.exitCode===null&&child.signalCode===null){const done=new Promise(r=>child.once('exit',r));child.kill('SIGKILL');await done;}server.closeAllConnections();await new Promise(r=>server.close(r));fs.rmSync(profile,{recursive:true,force:true});}
