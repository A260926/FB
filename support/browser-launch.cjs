'use strict';
const fs=require('node:fs'), path=require('node:path'), os=require('node:os');
const http=require('node:http'), {spawn}=require('node:child_process');
const delay=ms=>new Promise(r=>setTimeout(r,ms));
async function launch({root, routes={}, executable}) {
  const server=http.createServer((req,res)=>{
    const pathname=new URL(req.url,'http://localhost').pathname;
    if(routes[pathname]) return routes[pathname](req,res);
    const file=path.resolve(root,'.'+decodeURIComponent(pathname));
    if(!file.startsWith(path.resolve(root)+path.sep)) {res.writeHead(403);return res.end();}
    try {const bytes=fs.readFileSync(file);res.setHeader('Content-Type',file.endsWith('.html')?'text/html':file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':'application/octet-stream');res.end(bytes);}catch {res.writeHead(404);res.end('missing');}
  });
  await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve);});
  const origin='http://127.0.0.1:'+server.address().port;
  const profile=fs.mkdtempSync(path.join(os.tmpdir(),'browser-session-'));
  const binary=executable || process.env.CHROME_BIN || (process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'chromium');
  let stderr='', child=spawn(binary,['--headless=new','--no-sandbox','--no-first-run','--no-default-browser-check','--disable-background-networking','--disable-dev-shm-usage','--remote-debugging-port=0','--remote-allow-origins=*','--user-data-dir='+profile,'--window-size=1200,900','about:blank'],{stdio:['ignore','ignore','pipe']});
  let spawnError;child.once('error',e=>{spawnError=e;});child.stderr.on('data',b=>{stderr=(stderr+b).slice(-12000);});
  let ws,closed=false; const pending=new Map();let seq=0;
  async function close(){if(closed)return;closed=true;if(ws)ws.close();child.kill('SIGTERM');server.closeAllConnections();await new Promise(r=>server.close(r));for(let n=0;n<40&&child.exitCode===null;n++)await delay(50);if(child.exitCode===null)child.kill('SIGKILL');fs.rmSync(profile,{recursive:true,force:true,maxRetries:5,retryDelay:100});}
  try {
    const portFile=path.join(profile,'DevToolsActivePort');
    for(let n=0;n<150&&!fs.existsSync(portFile);n++){if(spawnError)throw spawnError;if(child.exitCode!==null)throw Error('Browser exit '+child.exitCode+' '+stderr);await delay(100);}
    if(!fs.existsSync(portFile))throw Error('Browser startup timeout '+stderr);
    const port=fs.readFileSync(portFile,'utf8').split('\n')[0];
    const targets=await (await fetch('http://127.0.0.1:'+port+'/json/list')).json();
    const page=targets.find(x=>x.type==='page');if(!page)throw Error('No browser page');
    ws=new WebSocket(page.webSocketDebuggerUrl);
    await new Promise((resolve,reject)=>{ws.addEventListener('open',resolve,{once:true});ws.addEventListener('error',reject,{once:true});});
    ws.addEventListener('message',e=>{const v=JSON.parse(e.data);if(!v.id)return;const p=pending.get(v.id);if(!p)return;pending.delete(v.id);clearTimeout(p.timer);v.error?p.reject(Error(JSON.stringify(v.error))):p.resolve(v.result);});
    function send(method,params={}){return new Promise((resolve,reject)=>{const id=++seq;const timer=setTimeout(()=>{pending.delete(id);reject(Error('CDP timeout '+method));},15000);pending.set(id,{resolve,reject,timer});ws.send(JSON.stringify({id,method,params}));});}
    async function evaluate(expression){const r=await send('Runtime.evaluate',{expression,awaitPromise:true,returnByValue:true});if(r.exceptionDetails)throw Error(JSON.stringify(r.exceptionDetails));return r.result.value;}
    async function until(expression,limit=100){for(let n=0;n<limit;n++){if(await evaluate(expression))return;await delay(30);}throw Error('Browser condition timeout '+expression);}
    async function navigate(route){await send('Page.navigate',{url:origin+route});}
    await send('Page.enable'); await send('Runtime.enable');
    return {origin,send,evaluate,until,navigate,close};
  } catch(e){await close();throw e;}
}
module.exports={launch};
