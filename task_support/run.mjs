import {createServer} from 'node:http';
import {readFile,writeFile,mkdir,rm,mkdtemp,stat} from 'node:fs/promises';
import {resolve,extname,join} from 'node:path';
import {tmpdir} from 'node:os';
import {spawn} from 'node:child_process';
const root=resolve(import.meta.dirname,'..'),mode=process.argv[2]??'baseline';
if(!['baseline','target','serve'].includes(mode))throw Error('mode baseline|target|serve');
if(mode==='target'){
 await rm(join(root,'out'),{recursive:true,force:true});
 for(const p of ['tests/async-cut.test.mjs','examples/async-cut.mjs'])if(!(await stat(join(root,p))).size)throw Error('empty '+p);
}
let resultResolve;const result=new Promise(r=>resultResolve=r);let reported=false;
const types={'.mjs':'text/javascript','.js':'text/javascript','.html':'text/html','.json':'application/json','.css':'text/css'};
const server=createServer(async(req,res)=>{try{
 const url=new URL(req.url,'http://localhost');
 if(url.pathname==='/__report'&&req.method==='POST'){
  if(reported){res.writeHead(409).end();return;}reported=true;
  let body='';for await(const c of req){body+=c;if(body.length>1000000)throw Error('large report');}
  const data=JSON.parse(body);res.end('ok');resultResolve(data);return;
 }
 const path=resolve(root,'.'+decodeURIComponent(url.pathname==='/'?'/index.html':url.pathname));
 if(!path.startsWith(root+'/')){res.writeHead(403).end();return;}
 res.setHeader('Content-Type',types[extname(path)]??'application/octet-stream');res.end(await readFile(path));
}catch(e){res.writeHead(404).end(String(e));}});
await new Promise(r=>server.listen(0,'127.0.0.1',r));const port=server.address().port;
if(mode==='serve'){console.log('http://127.0.0.1:'+port);await new Promise(()=>{});}
else{
 const profile=await mkdtemp(join(tmpdir(),'workbench-browser-'));
 const chrome=process.env.CHROME_BIN??'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
 let stderr='';const child=spawn(chrome,['--headless=new','--disable-gpu','--no-first-run','--no-default-browser-check','--disable-background-networking','--user-data-dir='+profile,'http://127.0.0.1:'+port+'/task_support/page.html?mode='+mode],{stdio:['ignore','ignore','pipe']});
 child.stderr.on('data',b=>stderr+=b);const early=new Promise((_,reject)=>{child.once('error',reject);child.once('exit',(c,s)=>reject(Error('browser exited before report '+c+' '+s+' '+stderr.slice(-1500))));});
 let timer;try{
  const data=await Promise.race([result,early,new Promise((_,reject)=>{timer=setTimeout(()=>reject(Error('browser report timeout '+stderr.slice(-1500))),30000);})]);
  if(data.error)throw Error(data.error);
  const expected=mode==='baseline'?['baseline']:['TestPayload','TestEligibility','TestHistorySelection','consumer','example'];
  if(JSON.stringify(Object.keys(data.groups))!==JSON.stringify(expected)||expected.some(k=>!(data.groups[k]>0)))throw Error('missing/zero group');
  if(mode==='target'){
   if(data.example?.scenario!=='async-cut'||data.example.observed!==true||JSON.stringify(data.example.runs?.map(r=>r.status))!==JSON.stringify(['cut','copied','rejected']))throw Error('observed example output missing');
   await mkdir(join(root,'out'),{recursive:true});await writeFile(join(root,'out/async-cut.json'),JSON.stringify(data.example,null,2)+'\n');
  }
  console.log((mode==='baseline'?'TRIX_BROWSER_BASELINE_PASS':'ASYNC_CUT_TARGET_PASS')+' '+JSON.stringify(data));
 }finally{clearTimeout(timer);child.kill('SIGTERM');server.closeAllConnections();server.close();await new Promise(r=>setTimeout(r,150));await rm(profile,{recursive:true,force:true}).catch(()=>{});}
}
