import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import {spawn} from 'node:child_process';
import {serve} from '../app/server.mjs';
const delay=ms=>new Promise(resolve=>setTimeout(resolve,ms));
export async function withPage(action) {
  const server=await serve();
  const profile=await fs.mkdtemp(path.join(os.tmpdir(),'review-chrome-'));
  const chrome=spawn(process.env.CHROME_BIN||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',[
    '--headless=new','--no-first-run','--no-default-browser-check','--disable-background-networking',
    '--disable-component-update','--disable-sync','--remote-debugging-port=0',
    `--user-data-dir=${profile}`,'about:blank'
  ],{stdio:['ignore','ignore','pipe']});
  let diagnostic='';chrome.stderr.on('data',b=>{diagnostic=(diagnostic+b.toString()).slice(-5000);});
  let spawnError;chrome.on('error',e=>{spawnError=e;});
  let socket;
  try {
    let port;
    for(let i=0;i<120;i++) {
      if(spawnError) throw spawnError;
      if(chrome.exitCode!==null||chrome.signalCode) throw Error(`Chrome exited ${chrome.exitCode} signal=${chrome.signalCode}: ${diagnostic}`);
      try {port=(await fs.readFile(path.join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];break;}catch{}
      await delay(50);
    }
    if(!port) throw Error('Chrome DevTools startup timed out: '+diagnostic);
    const targets=await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
    const target=targets.find(t=>t.type==='page');
    socket=new WebSocket(target.webSocketDebuggerUrl);
    await new Promise((resolve,reject)=>{socket.addEventListener('open',resolve,{once:true});socket.addEventListener('error',reject,{once:true});});
    let id=0;const pending=new Map();const errors=[];
    socket.addEventListener('message',event=>{
      const message=JSON.parse(event.data);
      if(message.method==='Runtime.exceptionThrown') errors.push(message.params.exceptionDetails.text);
      const entry=pending.get(message.id);
      if(entry){pending.delete(message.id);clearTimeout(entry.timer);message.error?entry.reject(Error(JSON.stringify(message.error))):entry.resolve(message.result);}
    });
    const send=(method,params={})=>new Promise((resolve,reject)=>{
      const key=++id;const timer=setTimeout(()=>{pending.delete(key);reject(Error('CDP timeout '+method));},10000);
      pending.set(key,{resolve,reject,timer});socket.send(JSON.stringify({id:key,method,params}));
    });
    const evaluate=async(fn,arg)=>{
      const result=await send('Runtime.evaluate',{expression:`(${fn.toString()})(${JSON.stringify(arg)??'undefined'})`,awaitPromise:true,returnByValue:true});
      if(result.exceptionDetails) throw Error(result.exceptionDetails.exception?.description||result.exceptionDetails.text);
      return result.result.value;
    };
    await send('Runtime.enable');await send('Page.enable');
    await send('Page.navigate',{url:server.url});
    let ready=false;
    for(let i=0;i<120;i++){ready=await evaluate(()=>!!window.ready);if(ready)break;await delay(50);}
    if(!ready)throw Error('page did not become ready: '+errors.join('; '));
    const result=await action({send,evaluate,url:server.url});
    if(errors.length)throw Error('browser exceptions: '+errors.join('; '));
    return result;
  } finally {
    socket?.close();
    if(chrome.exitCode===null){chrome.kill('SIGTERM');await Promise.race([new Promise(resolve=>chrome.once('exit',resolve)),delay(3000)]);if(chrome.exitCode===null)chrome.kill('SIGKILL');}
    await server.close();
    await fs.rm(profile,{recursive:true,force:true,maxRetries:5,retryDelay:100});
  }
}
