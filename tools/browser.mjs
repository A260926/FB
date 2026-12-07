import {spawn} from 'node:child_process';
import {mkdtemp,readFile,rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {createAppServer} from '../server/http.mjs';
const pause=ms=>new Promise(resolve=>setTimeout(resolve,ms));

export async function browserReplay(mode) {
  const profile=await mkdtemp(join(tmpdir(),'build-page-chrome-'));
  const {server}=createAppServer();
  await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve)});
  const origin=`http://127.0.0.1:${server.address().port}`;
  const chrome=process.env.CHROME_BIN || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
  const child=spawn(chrome,['--headless=new','--no-first-run','--no-default-browser-check','--disable-background-networking','--disable-component-update','--remote-debugging-port=0',`--user-data-dir=${profile}`,'about:blank'],{stdio:['ignore','ignore','pipe']});
  let diagnostics='';child.stderr.on('data',chunk=>{diagnostics=(diagnostics+chunk).slice(-4000)});
  let launchError; child.on('error',error=>{launchError=error});
  let ws;
  try {
    let port;
    for(let i=0;i<150;i++) {
      if(launchError) throw launchError;
      try {port=(await readFile(join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];break} catch {}
      if(child.exitCode!==null || child.signalCode!==null) throw new Error(`Chrome exited ${child.exitCode}/${child.signalCode}: ${diagnostics}`);
      await pause(20);
    }
    if(!port) throw new Error('Chrome debugger did not start: '+diagnostics);
    const pages=await fetch(`http://127.0.0.1:${port}/json/list`).then(r=>r.json());
    const page=pages.find(p=>p.type==='page');
    ws=new WebSocket(page.webSocketDebuggerUrl);
    await new Promise((resolve,reject)=>{ws.onopen=resolve;ws.onerror=reject});
    let next=0; const pending=new Map();
    ws.onmessage=event=>{
      const msg=JSON.parse(event.data), slot=pending.get(msg.id);
      if(slot) { pending.delete(msg.id); msg.error ? slot.reject(new Error(JSON.stringify(msg.error))) : slot.resolve(msg.result); }
    };
    const send=(method,params={})=>new Promise((resolve,reject)=>{
      const id=++next;
      const timer=setTimeout(()=>{pending.delete(id);reject(new Error('CDP timeout: '+method))},5000);
      pending.set(id,{resolve:value=>{clearTimeout(timer);resolve(value)},reject:error=>{clearTimeout(timer);reject(error)}});
      ws.send(JSON.stringify({id,method,params}));
    });
    await send('Page.enable');
    await send('Page.navigate',{url:`${origin}/tests/page.html?mode=${mode}`});
    for(let i=0;i<600;i++) {
      const result=await send('Runtime.evaluate',{expression:'window.__result',returnByValue:true});
      const value=result.result?.value;
      if(value) { if(!value.ok) throw new Error(value.error); return value; }
      await pause(20);
    }
    throw new Error('browser replay timed out without a result');
  } finally {
    ws?.close();
    if(child.exitCode===null && child.signalCode===null) {
      const exited=new Promise(resolve=>child.once('exit',resolve));child.kill('SIGKILL');
      await Promise.race([exited,pause(2000)]);
    }
    server.closeAllConnections(); await new Promise(resolve=>server.close(resolve));
    await rm(profile,{recursive:true,force:true,maxRetries:5,retryDelay:100});
  }
}
