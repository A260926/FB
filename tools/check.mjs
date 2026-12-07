import {spawn} from 'node:child_process';
import {mkdtemp, readFile, rm, mkdir, writeFile, stat} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {resolve, join} from 'node:path';
import {pathToFileURL} from 'node:url';

const mode = process.argv[2];
if (!['baseline','target'].includes(mode)) throw new Error('Use baseline or target');
const config = JSON.parse(await readFile(new URL('./contract.json', import.meta.url)));
await mkdir('out', {recursive:true});
await rm(`out/${mode}.json`, {force:true});
if (mode === 'target') for (const name of config.required) {
  const s = await stat(name).catch(()=>null);
  if (!s?.isFile() || s.size === 0) throw new Error(`Missing or empty: ${name}`);
}
const profile = await mkdtemp(join(tmpdir(), 'workbench-browser-'));
const executable = process.env.CHROME_BIN || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const chrome = spawn(executable, ['--headless=new','--no-sandbox','--disable-gpu',
  '--no-first-run','--no-default-browser-check','--disable-background-networking',
  '--allow-file-access-from-files', '--window-size=1000,800',
  '--remote-debugging-port=0', `--user-data-dir=${profile}`, 'about:blank'], {stdio:['ignore','ignore','pipe']});
let errors=''; chrome.stderr.on('data',x=>{errors += x.toString();});
const delay = ms => new Promise(r=>setTimeout(r,ms));
let ws;
const deadline = setTimeout(()=>{chrome.kill('SIGKILL');}, 45000);
try {
  let port;
  for(let i=0;i<200;i++) {
    try {port=Number((await readFile(join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0]);break;} catch{}
    if(chrome.exitCode!==null || chrome.signalCode) throw new Error(`Chrome exited ${chrome.exitCode}/${chrome.signalCode}: ${errors.slice(-1000)}`);
    await delay(50);
  }
  if(!port) throw new Error('Chrome startup timed out');
  const pages=await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
  ws=new WebSocket(pages.find(x=>x.type==='page').webSocketDebuggerUrl);
  await new Promise((ok,fail)=>{ws.addEventListener('open',ok,{once:true});ws.addEventListener('error',fail,{once:true});});
  let serial=0;const pending=new Map();const eventWaiters=new Map();
  const waitEvent=method=>new Promise(ok=>eventWaiters.set(method,ok));
  const send=(method,params={})=>new Promise((ok,fail)=>{const id=++serial;pending.set(id,{ok,fail});ws.send(JSON.stringify({id,method,params}));});
  ws.onmessage=async ({data})=>{
    const msg=JSON.parse(data);
    if(msg.id){const p=pending.get(msg.id);if(p){pending.delete(msg.id);msg.error?p.fail(new Error(JSON.stringify(msg.error))):p.ok(msg.result);}return;}
    if(eventWaiters.has(msg.method)){const ok=eventWaiters.get(msg.method);eventWaiters.delete(msg.method);ok(msg.params);}
    if(msg.method==='Runtime.bindingCalled' && msg.params.name==='browserInput') {
      const {id,method,params}=JSON.parse(msg.params.payload);
      try {
        if(!['Input.dispatchMouseEvent','Input.dispatchTouchEvent'].includes(method)) throw new Error('Unsupported input');
        await send(method,params);
        await send('Runtime.evaluate',{expression:`window.__inputDone(${id},null)`});
      } catch(e) { await send('Runtime.evaluate',{expression:`window.__inputDone(${id},${JSON.stringify(String(e))})`}); }
    }
  };
  await send('Runtime.enable');await send('Page.enable');
  await send('Emulation.setDeviceMetricsOverride',{width:1000,height:800,deviceScaleFactor:1,mobile:false});
  await send('Runtime.addBinding',{name:'browserInput'});
  const loaded=waitEvent('Page.loadEventFired');
  await send('Page.navigate',{url:pathToFileURL(resolve(`tests/${mode}.html`)).href});
  await Promise.race([loaded,delay(12000).then(()=>{throw Error('Page load timeout');})]);
  const r=await send('Runtime.evaluate',{expression:`new Promise((resolve,reject)=>{const start=Date.now();const tick=()=>{if(window.__result)resolve(window.__result);else if(Date.now()-start>25000)reject(Error('No completed browser suite'));else setTimeout(tick,20)};tick()})`,awaitPromise:true,returnByValue:true});
  if(r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails));
  const result=r.result.value;
  if(!result?.ok || result.cases<1 || result.assertions<1 || result.skipped || result.suite!==config.id+':'+mode) throw new Error(JSON.stringify(result));
  if(mode==='target') for(const group of config.groups) if(!result.groups?.includes(group)) throw new Error(`Unexecuted group: ${group}`);
  await writeFile(`out/${mode}.json`,JSON.stringify(result,null,2)+'\n');
  console.log(JSON.stringify(result));
} finally {
  clearTimeout(deadline);ws?.close();chrome.kill('SIGTERM');
  await Promise.race([new Promise(r=>chrome.once('exit',r)),delay(2000)]);
  if(chrome.exitCode===null) chrome.kill('SIGKILL');
  await rm(profile,{recursive:true,force:true,maxRetries:10,retryDelay:100});
}
