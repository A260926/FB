const fs=require('node:fs');
const os=require('node:os');
const path=require('node:path');
const http=require('node:http');
const {spawn}=require('node:child_process');
const {once}=require('node:events');

async function openBrowser(root){
 const chrome=process.env.CHROME_BIN || (process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'google-chrome');
 const profile=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-chrome-'));
 const server=http.createServer((req,res)=>{
  const url=new URL(req.url,'http://localhost');
  const files={'/browser.js':'.build/browser.js','/fixture.js':'test/fixture.js'};
  if(files[url.pathname]){res.setHeader('Content-Type','text/javascript');res.end(fs.readFileSync(path.join(root,files[url.pathname])));}
  else{res.setHeader('Content-Type','text/html');res.end('<!doctype html><meta charset="utf-8"><title>Router history fixture</title><main id="view"></main><script src="/browser.js"></script><script src="/fixture.js"></script>');}
 });
 server.listen(0,'127.0.0.1');await once(server,'listening');
 const origin='http://127.0.0.1:'+server.address().port;
 const child=spawn(chrome,['--headless=new','--no-sandbox','--disable-gpu','--disable-background-networking','--disable-component-update','--no-first-run','--no-default-browser-check','--remote-debugging-pipe','--user-data-dir='+profile,'about:blank'],{stdio:['ignore','ignore','pipe','pipe','pipe']});
 let tail='';child.stderr.on('data',d=>tail=(tail+d).slice(-5000));
 let sequence=0,buffer='';const pending=new Map();
 child.on('error',e=>{for(const p of pending.values())p.reject(e);});
 child.on('exit',(code,signal)=>{for(const p of pending.values())p.reject(new Error(`Chrome exit ${code}/${signal}: ${tail}`));});
 child.stdio[4].on('data',data=>{
  buffer+=data.toString();let pos;
  while((pos=buffer.indexOf('\0'))>=0){const raw=buffer.slice(0,pos);buffer=buffer.slice(pos+1);if(!raw)continue;const m=JSON.parse(raw);if(m.id&&pending.has(m.id)){const p=pending.get(m.id);pending.delete(m.id);clearTimeout(p.timer);m.error?p.reject(new Error(JSON.stringify(m.error))):p.resolve(m.result);}}
 });
 function call(method,params={},sessionId){
  const id=++sequence;
  return new Promise((resolve,reject)=>{const timer=setTimeout(()=>{pending.delete(id);reject(new Error('CDP timeout '+method+' '+tail));},10000);pending.set(id,{resolve,reject,timer});child.stdio[3].write(JSON.stringify({id,method,params,...(sessionId?{sessionId}:{})})+'\0');});
 }
 async function page(){
  const {targetId}=await call('Target.createTarget',{url:origin+'/a'});
  const {sessionId}=await call('Target.attachToTarget',{targetId,flatten:true});
  async function evaluate(expression){const r=await call('Runtime.evaluate',{expression,awaitPromise:true,returnByValue:true},sessionId);if(r.exceptionDetails)throw new Error(r.exceptionDetails.exception?.description || JSON.stringify(r.exceptionDetails));return r.result.value;}
  for(let i=0;i<200;i++){if(await evaluate('typeof window.runCase === "function"'))return {evaluate,close:()=>call('Target.closeTarget',{targetId})};await new Promise(r=>setTimeout(r,10));}
  throw new Error('Fixture did not load');
 }
 async function close(){
  try{await call('Browser.close');}catch{}
  if(child.exitCode===null){child.kill('SIGTERM');await Promise.race([once(child,'exit'),new Promise(r=>setTimeout(r,1500))]);}
  for(const p of pending.values())clearTimeout(p.timer);
  pending.clear();server.closeAllConnections();await new Promise(r=>server.close(r));
  fs.rmSync(profile,{recursive:true,force:true,maxRetries:4,retryDelay:50});
 }
 return {page,close,version:()=>call('Browser.getVersion')};
}
module.exports={openBrowser};
