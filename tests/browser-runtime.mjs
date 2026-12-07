import {spawn} from 'node:child_process';
import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
const delay=ms=>new Promise(r=>setTimeout(r,ms));
export async function browser(){
  const dir=await fs.mkdtemp(path.join(os.tmpdir(),'workbench-browser-'));
  const executable=process.env.CHROME||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
  const child=spawn(executable,['--headless=new','--no-sandbox','--no-first-run','--no-default-browser-check','--disable-background-networking','--remote-debugging-port=0','--user-data-dir='+dir],{stdio:['ignore','ignore','ignore']});
  let port;
  for(let n=0;n<200;n++){try{port=Number((await fs.readFile(path.join(dir,'DevToolsActivePort'),'utf8')).split('\n')[0]);break;}catch{}await delay(50);}
  if(!port){child.kill();throw new Error('Chrome debugging port unavailable');}
  const connections=[];
  return {
    async page(url){
      const t=await (await fetch('http://127.0.0.1:'+port+'/json/new?'+encodeURIComponent(url),{method:'PUT'})).json();
      const ws=new WebSocket(t.webSocketDebuggerUrl);connections.push(ws);
      await new Promise((r,j)=>{ws.onopen=r;ws.onerror=j;});
      let seq=0;const pending=new Map();
      ws.onmessage=event=>{const m=JSON.parse(event.data);if(m.id){const p=pending.get(m.id);pending.delete(m.id);m.error?p.reject(m.error):p.resolve(m.result);}};
      const call=(method,params={})=>new Promise((resolve,reject)=>{const id=++seq;pending.set(id,{resolve,reject});ws.send(JSON.stringify({id,method,params}));});
      const evaluate=async(expression)=>{const r=await call('Runtime.evaluate',{expression,awaitPromise:true,returnByValue:true});if(r.exceptionDetails)throw new Error(r.exceptionDetails.text+' '+JSON.stringify(r.exceptionDetails.exception));return r.result.value;};
      for(let n=0;n<100;n++){if(await evaluate('document.readyState')==='complete')break;await delay(25);}
      return {evaluate,close:()=>call('Page.close')};
    },
    async close(){for(const ws of connections)ws.close();child.kill('SIGTERM');await new Promise(r=>child.once('exit',r));await fs.rm(dir,{recursive:true,force:true});}
  };
}
