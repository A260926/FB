import {spawn} from 'node:child_process';
import {mkdtemp,readFile,rm,mkdir,writeFile,stat} from 'node:fs/promises';
import {tmpdir} from 'node:os';import path from 'node:path';
import {serve} from './server.mjs';
const mode=process.argv[2];if(!['baseline','target'].includes(mode))throw Error('use baseline or target');
const root=new URL('../',import.meta.url);const output=new URL('out/scroll-chain.json',root);
if(mode==='target'){
  await rm(output,{force:true});
  for(const name of ['tests/scroll-chain.browser.mjs','examples/scroll-chain.mjs']){const file=new URL(name,root);if(!(await stat(file)).isFile()||!(await readFile(file,'utf8')).trim())throw Error(`missing/empty ${name}`);}
}
const profile=await mkdtemp(path.join(tmpdir(),'drag-replay-'));const server=await serve();
const chrome=process.env.CHROME_BIN||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const child=spawn(chrome,[...(process.env.CHROME_SINGLE_PROCESS==='1'?['--single-process','--in-process-gpu']:[]),'--headless=new','--no-sandbox','--disable-gpu','--no-first-run','--no-default-browser-check','--remote-debugging-port=0',`--user-data-dir=${profile}`,'about:blank'],{stdio:['ignore','ignore','pipe']});
let stderr='';child.stderr.on('data',d=>{stderr+=d;});let socket;
try{
  const deadline=Date.now()+30000;let port;
  while(Date.now()<deadline){try{port=(await readFile(path.join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];break;}catch{}if((child.exitCode!==null||child.signalCode!==null))throw Error(`Chrome exited code=${child.exitCode} signal=${child.signalCode}: ${stderr.slice(-1000)}`);await new Promise(r=>setTimeout(r,50));}
  if(!port)throw Error(`Chrome startup timed out: ${stderr.slice(-1000)}`);
  const browserVersion=await (await fetch(`http://127.0.0.1:${port}/json/version`)).json();
  const tab=await (await fetch(`http://127.0.0.1:${port}/json/new?about:blank`,{method:'PUT'})).json();
  socket=new WebSocket(tab.webSocketDebuggerUrl);await new Promise((resolve,reject)=>{socket.onopen=resolve;socket.onerror=reject;});
  let seq=0;const pending=new Map();socket.onmessage=e=>{const m=JSON.parse(e.data);if(pending.has(m.id)){const {resolve,reject}=pending.get(m.id);pending.delete(m.id);m.error?reject(Error(JSON.stringify(m.error))):resolve(m.result);}};
  function cdp(method,params={}){return new Promise((resolve,reject)=>{const id=++seq;pending.set(id,{resolve,reject});socket.send(JSON.stringify({id,method,params}));});}
  await cdp('Page.enable');await cdp('Emulation.setDeviceMetricsOverride',{width:1000,height:800,deviceScaleFactor:1,mobile:false});
  await cdp('Page.navigate',{url:`http://127.0.0.1:${server.address().port}/tools/runner.html?mode=${mode}`});
  let result;
  while(Date.now()<deadline){const value=await cdp('Runtime.evaluate',{expression:'window.__result',returnByValue:true});result=value.result?.value;if(result)break;await new Promise(r=>setTimeout(r,25));}
  if(!result)throw Error('browser replay timed out');
  result.runtime={browser:browserVersion.Browser,protocol:browserVersion['Protocol-Version'],node:process.version,singleProcess:process.env.CHROME_SINGLE_PROCESS==='1'};
  console.log(JSON.stringify(result,null,2));if(!result.ok)throw Error(result.error);
  if(mode==='target'){await mkdir(new URL('out/',root),{recursive:true});await writeFile(output,JSON.stringify(result,null,2)+'\n');}
}finally{
  socket?.close();child.kill('SIGTERM');server.close();await new Promise(resolve=>{if(child.exitCode!==null||child.signalCode!==null)resolve();else {child.once('exit',resolve);setTimeout(()=>{child.kill('SIGKILL');resolve();},2000);}});await rm(profile,{recursive:true,force:true,maxRetries:5,retryDelay:100});
}
