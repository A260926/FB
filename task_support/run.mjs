import {createServer} from 'node:http';
import {readFile,stat,mkdir,writeFile,rm,mkdtemp} from 'node:fs/promises';
import {resolve,extname,join} from 'node:path';
import {tmpdir} from 'node:os';
import {spawn} from 'node:child_process';
import assert from 'node:assert/strict';
const mode=process.argv[2];assert(['baseline','target'].includes(mode),'baseline or target');
if(mode==='target')for(const p of ['tests/scopes.target.js','examples/scopes.js','examples/scopes.html'])assert((await stat(p)).size>0,'empty '+p);
await rm('reports',{recursive:true,force:true});await mkdir('reports');
const root=resolve('.');
const server=createServer(async(req,res)=>{try{const p=resolve(root,'.'+new URL(req.url,'http://local').pathname);assert(p.startsWith(root+'/'));const b=await readFile(p);res.setHeader('Content-Type',({'.js':'text/javascript','.css':'text/css','.html':'text/html'})[extname(p)]||'text/plain');res.end(b);}catch{res.statusCode=404;res.end('missing');}});
await new Promise(r=>server.listen(0,'127.0.0.1',r));
try{
 for(const runtime of ['dev','prod']){
  const profile=await mkdtemp(join(tmpdir(),'workbench-chrome-'));
  try{
   const chrome=process.env.CHROME||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
   const args=['--headless=new','--no-sandbox','--disable-gpu','--disable-background-networking','--no-first-run','--no-default-browser-check','--user-data-dir='+profile,'--dump-dom','--virtual-time-budget=5000',`http://127.0.0.1:${server.address().port}/task_support/page.html?mode=${mode}&runtime=${runtime}`];
   const child=spawn(chrome,args);let out='',err='';child.stdout.on('data',b=>out+=b);child.stderr.on('data',b=>err+=b);
   const timer=setTimeout(()=>child.kill('SIGKILL'),25000);
   const code=await new Promise((r,j)=>{child.on('error',j);child.on('close',r);});clearTimeout(timer);
   await writeFile(`reports/${runtime}.html`,out);await writeFile(`reports/${runtime}.stderr`,err);
   assert.equal(code,0,'Chrome exit');
   const m=out.match(/<pre id="result">([\s\S]*?)<\/pre>/);assert(m,'browser result missing');
   const result=JSON.parse(m[1].replaceAll('&amp;','&').replaceAll('&lt;','<').replaceAll('&gt;','>'));
   assert.equal(result.ok,true,JSON.stringify(result));
   console.log(JSON.stringify(result));
  }finally{await rm(profile,{recursive:true,force:true});}
 }
}finally{await new Promise(r=>server.close(r));}
