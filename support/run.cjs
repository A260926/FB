const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {spawn,spawnSync}=require('node:child_process');
const {pathToFileURL}=require('node:url');
const mode=process.argv[2]||'baseline';
const root=path.resolve(__dirname,'..');
const delay=ms=>new Promise(r=>setTimeout(r,ms));
async function main(){
 if(!['baseline','target'].includes(mode)) throw Error('mode must be baseline or target');
 if(mode==='target' && (!fs.existsSync(path.join(root,'tests/tab-dock.mjs')) || !fs.statSync(path.join(root,'tests/tab-dock.mjs')).size)) throw Error('Missing tests/tab-dock.mjs');
 const executable=process.env.CHROME_BIN || (process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':['chromium','chromium-browser','google-chrome'].find(x=>spawnSync('which',[x]).status===0));
 if(!executable) throw Error('Set CHROME_BIN to a Chromium browser');
 const profile=fs.mkdtempSync(path.join(os.tmpdir(),'tab-dock-browser-'));
 let chrome,ws,stderr='';const pending=new Map();let sequence=0;
 try{
  chrome=spawn(executable,['--headless','--no-sandbox','--disable-gpu','--disable-background-networking','--no-first-run','--no-default-browser-check','--allow-file-access-from-files','--host-resolver-rules=MAP * ~NOTFOUND','--user-data-dir='+profile,'--remote-debugging-port=0','about:blank'],{stdio:['ignore','ignore','pipe'],detached:true});
  chrome.stderr.on('data',b=>stderr+=b);chrome.on('error',e=>stderr+=e.message);
  const portFile=path.join(profile,'DevToolsActivePort');
  for(let i=0;!fs.existsSync(portFile)&&i<160;i++){if(chrome.exitCode!==null)throw Error('Browser exited '+chrome.exitCode+' '+stderr);await delay(50);}
  if(!fs.existsSync(portFile))throw Error('Browser startup timeout '+stderr);
  const port=fs.readFileSync(portFile,'utf8').split('\n')[0];
  const tabs=await(await fetch('http://127.0.0.1:'+port+'/json/list',{signal:AbortSignal.timeout(5000)})).json();
  const tab=tabs.find(t=>t.type==='page');if(!tab)throw Error('No browser page');
  ws=new WebSocket(tab.webSocketDebuggerUrl);
  await Promise.race([new Promise((r,j)=>{ws.addEventListener('open',r,{once:true});ws.addEventListener('error',j,{once:true});}),delay(5000).then(()=>{throw Error('Browser WebSocket open timeout')})]);
  ws.addEventListener('message',e=>{const m=JSON.parse(e.data);if(m.id&&pending.has(m.id)){const p=pending.get(m.id);pending.delete(m.id);m.error?p.reject(Error(JSON.stringify(m.error))):p.resolve(m.result);}});
  const call=(method,params={})=>new Promise((resolve,reject)=>{const id=++sequence;pending.set(id,{resolve,reject});ws.send(JSON.stringify({id,method,params}));});
  await call('Page.enable');await call('Page.navigate',{url:pathToFileURL(path.join(__dirname,'driver.html')).href+'?mode='+mode});
  const evaluated=await Promise.race([call('Runtime.evaluate',{expression:'new Promise((resolve,reject)=>{let n=0;const timer=setInterval(()=>{const result=document.getElementById("report");if(result){clearInterval(timer);resolve(result.textContent)}else if(++n>240){clearInterval(timer);reject(Error("No completed browser report"))}},25)})',awaitPromise:true,returnByValue:true}),delay(12000).then(()=>{throw Error('Browser report timeout '+stderr);})]);
  if(evaluated.exceptionDetails)throw Error(JSON.stringify(evaluated.exceptionDetails));
  const report=JSON.parse(Buffer.from(evaluated.result.value,'base64').toString('utf8'));console.log(JSON.stringify(report));
  if(!report.ok||report.mode!==mode||!report.baselineChecks)process.exitCode=1;
  if(mode==='target'&&!['membership','geometry','lifecycle'].every(g=>report.groups[g]>0))process.exitCode=1;
 }finally{
  ws?.close();if(chrome?.pid){chrome.kill('SIGTERM');try{process.kill(-chrome.pid,'SIGTERM');}catch{}}
  await delay(200);if(chrome?.exitCode===null)chrome.kill('SIGKILL');chrome?.stderr?.destroy();chrome?.unref();fs.rmSync(profile,{recursive:true,force:true,maxRetries:4,retryDelay:100});
 }
}
const completionWatchdog=setInterval(()=>{},1000);
main().then(()=>{clearInterval(completionWatchdog);process.exit(process.exitCode||0)}).catch(e=>{clearInterval(completionWatchdog);console.error(e);process.exit(1);});
