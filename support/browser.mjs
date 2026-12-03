import http from 'node:http';
import {readFile,mkdtemp,rm,access} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';
import path from 'node:path';
import os from 'node:os';
import {spawn} from 'node:child_process';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const mode=process.argv[2]||'baseline';
if(!['baseline','target'].includes(mode))throw Error('use baseline or target');
if(mode==='target')await access(path.join(root,'tests/slot-mode.browser.js'));
const version=JSON.parse(await readFile(path.join(root,'package.json'),'utf8')).version;
const server=http.createServer(async(req,res)=>{
 try{
  const name=decodeURIComponent(new URL(req.url,'http://localhost').pathname);
  const file=path.resolve(root,'.'+name);if(!file.startsWith(root+path.sep))throw Error('outside root');
  let data=await readFile(file);if(file===path.join(root,'src/Sortable.js'))data=Buffer.from(data.toString().replace("import { version } from '../package.json';",`const version = ${JSON.stringify(version)};`));
  res.setHeader('content-type',file.endsWith('.html')?'text/html':file.endsWith('.json')?'application/json':file.endsWith('.css')?'text/css':'text/javascript');res.end(data);
 }catch(e){res.writeHead(404);res.end('not found');}
});
await new Promise(r=>server.listen(0,'127.0.0.1',r));
const port=server.address().port;
const profile=await mkdtemp(path.join(os.tmpdir(),'sortable-baseline-'));
const browser=process.env.CHROME_BIN||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
let child,ws;const sleep=ms=>new Promise(r=>setTimeout(r,ms));
try{
 child=spawn(browser,['--headless=new','--no-first-run','--no-default-browser-check','--disable-gpu','--remote-debugging-port=0','--user-data-dir='+profile,'about:blank'],{stdio:['ignore','ignore','pipe']});
 let browserErrors='';child.stderr.on('data',x=>browserErrors+=x);child.on('error',e=>browserErrors+=e.message);
 let debugPort;
 for(let i=0;i<100;i++){try{debugPort=+(await readFile(path.join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];break;}catch{await sleep(100);}}
 if(!debugPort)throw Error('browser failed: '+browserErrors.slice(-1500));
 const pages=await(await fetch(`http://127.0.0.1:${debugPort}/json/list`)).json();
 ws=new WebSocket(pages.find(p=>p.type==='page').webSocketDebuggerUrl);
 await new Promise((resolve,reject)=>{ws.addEventListener('open',resolve,{once:true});ws.addEventListener('error',reject,{once:true});});
 let serial=0;const requests=new Map();const errors=[];
 const send=(method,params={})=>new Promise((resolve,reject)=>{const id=++serial;requests.set(id,{resolve,reject});ws.send(JSON.stringify({id,method,params}));});
 const mouse=(type,p,buttons=0)=>send('Input.dispatchMouseEvent',{type,x:p.x,y:p.y,button:type==='mouseMoved'?'none':'left',buttons,clickCount:type==='mouseMoved'?0:1});
 ws.addEventListener('message',async e=>{
  const m=JSON.parse(e.data);
  if(m.id){const p=requests.get(m.id);requests.delete(m.id);if(p)m.error?p.reject(Error(JSON.stringify(m.error))):p.resolve(m.result);}
  if(m.method==='Runtime.exceptionThrown')errors.push(m.params.exceptionDetails.text);
  if(m.method==='Runtime.bindingCalled'&&m.params.name==='__dragRequest'){
   const d=JSON.parse(m.params.payload);let failure;
   try{
    await mouse('mouseMoved',d.start);await mouse('mousePressed',d.start,1);await sleep(80);
    await mouse('mouseMoved',{x:d.start.x+7,y:d.start.y+7},1);await sleep(100);
    for(let i=1;i<=12;i++){await mouse('mouseMoved',{x:d.start.x+(d.end.x-d.start.x)*i/12,y:d.start.y+(d.end.y-d.start.y)*i/12},1);await sleep(25);}
    await sleep(200);await mouse('mouseReleased',d.end);await sleep(80);
   }catch(e){failure=e.message;}
   await send('Runtime.evaluate',{expression:`window.__dragDone(${d.id},${JSON.stringify(failure||null)})`});
  }
 });
 await send('Page.enable');await send('Runtime.enable');await send('Runtime.addBinding',{name:'__dragRequest'});
 await send('Page.navigate',{url:`http://127.0.0.1:${port}/support/page.html`});
 for(let i=0;i<100;i++){const r=await send('Runtime.evaluate',{expression:'typeof window.runCase'});if(r.result.value==='function')break;await sleep(50);}
 const result=await send('Runtime.evaluate',{expression:`window.runCase(${JSON.stringify(mode)})`,awaitPromise:true,returnByValue:true});
 if(result.exceptionDetails)throw Error(result.exceptionDetails.exception?.description||JSON.stringify(result.exceptionDetails));
 if(!result.result.value?.ok)throw Error(JSON.stringify({result,errors}));
 console.log(JSON.stringify({mode,...result.result.value},null,2));
}catch(e){console.error(e.stack);process.exitCode=1;}
finally{ws?.close();child?.kill('SIGTERM');server.close();await sleep(500);await rm(profile,{recursive:true,force:true,maxRetries:5,retryDelay:100});}
