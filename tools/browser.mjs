import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
export async function openBrowser() {
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'drawing-review-chrome-'));
  const bin = process.env.CHROME_BIN || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
  const child = spawn(bin,['--headless=new','--no-first-run','--no-default-browser-check','--disable-background-networking','--disable-component-update','--remote-debugging-port=0','--remote-allow-origins=*','--user-data-dir='+profile,'about:blank'],{stdio:['ignore','ignore','pipe']});
  let socket, errors = '';
  try {
    const endpoint = await new Promise((resolve,reject) => {
      const timer=setTimeout(()=>reject(Error('Chrome endpoint timeout: '+errors.slice(-1000))),12000);
      child.once('error',e=>{clearTimeout(timer);reject(e);});
      child.once('exit',(code,signal)=>{clearTimeout(timer);reject(Error('Chrome exited '+JSON.stringify({code,signal})+': '+errors.slice(-1000)));});
      child.stderr.on('data',data=>{errors+=data;const match=errors.match(/DevTools listening on (ws:\/\/\S+)/);if(match){clearTimeout(timer);resolve(match[1]);}});
    });
    socket=new WebSocket(endpoint);
    await new Promise((resolve,reject)=>{socket.onopen=resolve;socket.onerror=reject;});
    let id=0;const pending=new Map();
    socket.onmessage=event=>{const row=JSON.parse(event.data);if(row.id){const p=pending.get(row.id);if(!p)return;pending.delete(row.id);clearTimeout(p.timer);row.error?p.reject(Error(JSON.stringify(row.error))):p.resolve(row.result);}};
    function call(method,params={},sessionId) {return new Promise((resolve,reject)=>{const n=++id;const timer=setTimeout(()=>{pending.delete(n);reject(Error('CDP timeout '+method));},15000);pending.set(n,{resolve,reject,timer});socket.send(JSON.stringify({id:n,method,params,...(sessionId?{sessionId}:{})}));});}
    const {targetId}=await call('Target.createTarget',{url:'about:blank',width:1280,height:1100});
    const {sessionId}=await call('Target.attachToTarget',{targetId,flatten:true});
    const pageCall=(method,params)=>call(method,params,sessionId);
    await pageCall('Page.enable');
    await pageCall('Runtime.enable');
    const evaluate=async (fn,...args)=>{
      const expression=typeof fn==='function'?`(${fn.toString()})(...${JSON.stringify(args)})`:fn;
      const r=await pageCall('Runtime.evaluate',{expression,awaitPromise:true,returnByValue:true,userGesture:true});
      if(r.exceptionDetails)throw Error(r.exceptionDetails.exception?.description||r.exceptionDetails.text);
      return r.result.value;
    };
    return {
      async goto(url) {await evaluate('window.appReady=false');await pageCall('Page.navigate',{url});const until=Date.now()+10000;while(Date.now()<until){if(await evaluate('!!window.appReady'))return;await new Promise(r=>setTimeout(r,25));}throw Error('Application did not become ready');},
      evaluate,
      mouse: (type,x,y,extra={})=>pageCall('Input.dispatchMouseEvent',{type,x,y,...extra}),
      touch: (type,points)=>pageCall('Input.dispatchTouchEvent',{type,touchPoints:points}),
      async close() {try{await call('Browser.close');}catch{} socket.close();if(child.exitCode===null){child.kill('SIGTERM');await Promise.race([new Promise(r=>child.once('exit',r)),new Promise(r=>setTimeout(r,2000))]);}fs.rmSync(profile,{recursive:true,force:true});}
    };
  } catch(e) {socket?.close();child.kill('SIGTERM');fs.rmSync(profile,{recursive:true,force:true});throw e;}
}
