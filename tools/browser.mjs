import fs from 'node:fs';import path from 'node:path';import os from 'node:os';import http from 'node:http';import {spawn} from 'node:child_process';import {fileURLToPath} from 'node:url';import {randomUUID} from 'node:crypto';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..'),mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw Error('usage: node tools/browser.mjs baseline|target');
const artifacts=path.join(root,'artifacts',mode);fs.rmSync(artifacts,{recursive:true,force:true});fs.mkdirSync(artifacts,{recursive:true});
const required=mode==='target'?['components.js','tests/components.test.js','examples/recursive.js']:['tests/baseline.test.js'];
for(const name of required){const file=path.join(root,name);if(!fs.existsSync(file)||!fs.statSync(file).isFile()||!fs.readFileSync(file,'utf8').trim())throw Error('missing/empty '+name)}
const mime={'.js':'text/javascript','.mjs':'text/javascript','.html':'text/html','.json':'application/json'};
const server=http.createServer((req,res)=>{const file=path.resolve(root,'.'+decodeURIComponent(new URL(req.url,'http://local').pathname));if(!file.startsWith(root+path.sep)){res.writeHead(403).end();return}try{res.writeHead(200,{'Content-Type':mime[path.extname(file)]||'text/plain','Cache-Control':'no-store'});res.end(fs.readFileSync(file))}catch{res.writeHead(404).end()}});
await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve)});
const profile=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-browser-')),nonce=randomUUID();let timer;
try{
 const chrome=process.env.CHROME_BIN||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
 const args=['--headless','--disable-gpu','--no-first-run','--disable-background-networking','--no-default-browser-check','--user-data-dir='+profile,'--dump-dom','--virtual-time-budget=7000','http://127.0.0.1:'+server.address().port+'/test_support/runner.html?mode='+mode+'&nonce='+nonce];
 const child=spawn(chrome,args,{stdio:['ignore','pipe','pipe']});let out='',err='';child.stdout.on('data',x=>out+=x);child.stderr.on('data',x=>err+=x);
 const status=await new Promise((resolve,reject)=>{timer=setTimeout(()=>{child.kill('SIGKILL');reject(Error('browser timeout'))},25000);child.once('error',reject);child.once('close',resolve)});clearTimeout(timer);
 fs.writeFileSync(path.join(artifacts,'browser.html'),out);fs.writeFileSync(path.join(artifacts,'chrome.log'),err);
 const match=out.match(/<pre id="report">([\s\S]*?)<\/pre>/);if(status!==0||!match)throw Error('Chrome failed or no report: '+status);
 const decode=s=>s.replace(/&quot;/g,'"').replace(/&lt;/g,'<').replace(/&gt;/g,'>').replace(/&amp;/g,'&');const report=JSON.parse(decode(match[1]));
 if(report.nonce!==nonce||report.ok!==true||report.assertions<1||report.groups.length!==(mode==='target'?4:1))throw Error(JSON.stringify(report));
 fs.writeFileSync(path.join(artifacts,'report.json'),JSON.stringify(report,null,2)+'\n');console.log('BROWSER_PASS '+mode+' assertions='+report.assertions+' groups='+report.groups.map(x=>x.name).join(','));
}finally{clearTimeout(timer);await new Promise(r=>server.close(r));fs.rmSync(profile,{recursive:true,force:true,maxRetries:3,retryDelay:100})}
