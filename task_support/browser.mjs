import http from 'node:http';
import {existsSync,statSync} from 'node:fs';
import {readFile,stat,mkdtemp,rm} from 'node:fs/promises';
import {spawn} from 'node:child_process';
import {resolve,extname,sep} from 'node:path';
import {tmpdir} from 'node:os';
const root=process.cwd();
const baseline=process.argv.includes('--baseline');
const serve=process.argv.includes('--serve');
const target='tests/list-numbering.test.js';
const modules=baseline?['tests/baseline.js']:['tests/baseline.js',target];
if(!serve) for(const file of modules) if(!(await stat(resolve(root,file))).isFile()) throw Error('Required test file missing: '+file);
const harness=`<!doctype html><html><meta charset="utf-8"><body><pre id="result">RUNNING</pre><script type="module">
const lines=[];let assertions=0;
const encode=value=>btoa(Array.from(new TextEncoder().encode(JSON.stringify(value)),b=>String.fromCharCode(b)).join(''));
function check(condition,message){assertions++;if(!condition)throw Error(message);}
try{for(const file of ${JSON.stringify(modules)}){const test=await import('/'+file);if(typeof test.run!=='function')throw Error(file+' must export run(check)');const before=assertions;const label=await test.run(check);if(assertions===before)throw Error(file+' ran no assertions');lines.push(label||file+' passed');}
lines.push('ASSERTIONS='+assertions);document.querySelector('#result').textContent=encode({pass:true,lines});}
catch(e){document.querySelector('#result').textContent=encode({pass:false,error:e.stack||String(e),lines});}
</script></body></html>`;
const server=http.createServer(async(req,res)=>{try{
 if(req.url==='/__checks__'){res.setHeader('Content-Type','text/html');res.end(harness);return;}
 const pathname=decodeURIComponent(new URL(req.url,'http://local').pathname);
 const file=resolve(root,'.'+(pathname==='/'?'/demo/index.html':pathname));
 if(!file.startsWith(root+sep)){res.writeHead(403).end();return;}
 let content=await readFile(file);
 if(extname(file)==='.json'){
  const data=JSON.parse(content);content='export default '+JSON.stringify(data)+';\n'+Object.keys(data).filter(k=>/^[A-Za-z_$][\w$]*$/.test(k)).map(k=>'export const '+k+'='+JSON.stringify(data[k])+';').join('\n');
 }else if(extname(file)==='.js'||extname(file)==='.mjs'){
  content=content.toString().replace(/(from\s*|import\s*)(["'])([^"']+)\2/g,(all,prefix,quote,spec)=>{
   let candidate;
   if(spec==='dompurify')candidate=resolve(root,'vendor/dompurify/purify.es.mjs');
   else if(spec.startsWith('trix/'))candidate=resolve(root,'src',spec);
   else if(spec.startsWith('.'))candidate=resolve(file,'..',spec);
   else if(existsSync(resolve(file,'..',spec+'.js')))candidate=resolve(file,'..',spec+'.js');
   else return all;
   if(existsSync(candidate)&&statSync(candidate).isDirectory())candidate=resolve(candidate,'index.js');
   else if(!extname(candidate))candidate+='.js';
   return prefix+quote+'/'+candidate.slice(root.length+1).split(sep).join('/')+quote;
  });
 }res.setHeader('Content-Type',({'.js':'text/javascript','.mjs':'text/javascript','.html':'text/html','.json':'text/javascript','.css':'text/css'})[extname(file)]||'text/plain');res.end(content);
}catch(e){res.writeHead(404).end('Missing resource');}});
await new Promise(r=>server.listen(0,'127.0.0.1',r));
const url='http://127.0.0.1:'+server.address().port;
if(serve){console.log(url+'/demo/index.html');}else{
 const profile=await mkdtemp(resolve(tmpdir(),'workbench-trix-browser-'));
 let browser,socket;
 try{
 browser=spawn(process.env.CHROME_BIN||'chromium',['--headless','--disable-gpu','--use-mock-keychain','--no-sandbox','--single-process','--no-zygote','--disable-dev-shm-usage','--disable-background-networking','--no-first-run','--no-default-browser-check','--user-data-dir='+profile,'--remote-debugging-port=0','about:blank']);
 let err='';browser.stderr.on('data',d=>err+=d);browser.stdout.resume();
 let endpoint;
 for(let n=0;n<200;n++){endpoint=err.match(/DevTools listening on (ws:\/\/[^\s]+)/)?.[1];if(endpoint)break;if(browser.exitCode!==null)throw Error(err);await new Promise(r=>setTimeout(r,25));}
 if(!endpoint)throw Error('No browser debugger endpoint: '+err.slice(-1500));
 const pages=await (await fetch('http://'+new URL(endpoint).host+'/json/list')).json();
 const page=pages.find(p=>p.type==='page');if(!page)throw Error('No browser page');
 socket=new WebSocket(page.webSocketDebuggerUrl);await new Promise((r,j)=>{socket.addEventListener('open',r,{once:true});socket.addEventListener('error',j,{once:true});});
 let seq=0;const pending=new Map();const blockedExternal=[];
 socket.addEventListener('message',e=>{const m=JSON.parse(e.data);if(m.method==='Fetch.requestPaused'){const p=m.params;const allowed=p.request.url.startsWith(url+'/')||/^(data:|blob:|about:)/.test(p.request.url);if(!allowed)blockedExternal.push(p.request.url);call(allowed?'Fetch.continueRequest':'Fetch.failRequest',allowed?{requestId:p.requestId}:{requestId:p.requestId,errorReason:'BlockedByClient'}).catch(()=>{});}if(m.id&&pending.has(m.id)){const {r,j}=pending.get(m.id);pending.delete(m.id);m.error?j(Error(JSON.stringify(m.error))):r(m.result);}});
 const call=(method,params={})=>new Promise((r,j)=>{const id=++seq;pending.set(id,{r,j});socket.send(JSON.stringify({id,method,params}));});
 await call('Fetch.enable',{patterns:[{urlPattern:'*'}]});await call('Page.enable');await call('Page.navigate',{url:url+'/__checks__'});
 let encoded;
 for(let n=0;n<600;n++){const v=await call('Runtime.evaluate',{expression:'document.querySelector("#result")?.textContent',returnByValue:true});encoded=v.result?.value;if(encoded&&encoded!=='RUNNING')break;await new Promise(r=>setTimeout(r,25));}
 if(!encoded||encoded==='RUNNING')throw Error('Browser test modules did not finish');
 const result=JSON.parse(Buffer.from(encoded,'base64').toString());
 for(const line of result.lines)console.log(line);
 if(!result.pass)throw Error(result.error);
 if(blockedExternal.length)throw Error('External runtime request blocked: '+blockedExternal.join(','));
 console.log('OFFLINE_LOCAL_ORIGIN_ONLY');
 }finally{
 if(socket)socket.close();
 if(browser&&browser.exitCode===null){const closed=new Promise(r=>browser.once('close',r));browser.kill('SIGTERM');await closed;}
 await rm(profile,{recursive:true,force:true});await new Promise(r=>server.close(r));
 }
}
