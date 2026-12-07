import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import {spawn} from 'node:child_process';
const root=path.resolve(import.meta.dirname,'..');
const mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw Error('usage: node task_support/run.mjs baseline|target');
if(mode==='baseline'){const child=spawn(process.execPath,['--no-warnings','--experimental-loader',path.join(root,'task_support/loader.mjs'),path.join(root,'task_support/node-baseline.mjs')],{cwd:root,stdio:'inherit'});const code=await new Promise(r=>child.on('exit',r));process.exit(code??1)}
const cfg=JSON.parse(fs.readFileSync(path.join(root,'task_support/config.json')));
const file=mode==='baseline'?'task_support/baseline.js':cfg.target;
if(!fs.existsSync(path.join(root,file)))throw Error('missing contract module '+file);
let fixture=null;
if(cfg.ssr){
 const ssr=mode==='baseline'?'task_support/ssr-baseline.mjs':cfg.ssr;
 const child=spawn(process.execPath,['--no-warnings','--experimental-loader',path.join(root,'task_support/loader.mjs'),path.join(root,'task_support/ssr-child.mjs'),ssr],{cwd:root,stdio:['ignore','pipe','pipe']});
 let out='',err='';child.stdout.on('data',d=>out+=d);child.stderr.on('data',d=>err+=d);
 const code=await new Promise(r=>child.on('exit',r));if(code)throw Error('SSR failed '+err);
 fixture=JSON.parse(out);if(!fixture.checks||fixture.checks<2)throw Error('SSR no assertions');
}
const groups=mode==='baseline'?['existing','gap']:cfg.groups;
const bootstrap=`import cases from '/${file}';
import {runCases} from '/task_support/cases.mjs';
try {
 const report=await runCases(cases,{fixture:${JSON.stringify(fixture?.value??null)}},${JSON.stringify(groups)});
 ${mode==='target'?`const {runDemo}=await import('/${cfg.demo}');let demoChecks=0;const check=(ok,message)=>{demoChecks++;if(!ok)throw Error(message||'demo assertion')};const el=await runDemo({check,fixture:${JSON.stringify(fixture?.value??null)}});if(!demoChecks||!(el instanceof Element)||!el.isConnected)throw Error('demo must assert and mount real DOM');report.count+=demoChecks;`:''}
 document.querySelector('#report').textContent=JSON.stringify({ok:true,...report,ssrChecks:${fixture?.checks??0}});
} catch(e){document.querySelector('#report').textContent=JSON.stringify({ok:false,error:e.stack})}
document.querySelector('#report').dataset.done='yes';`;
const server=http.createServer((req,res)=>{
 let url=decodeURIComponent(new URL(req.url,'http://localhost').pathname);
 if(url==='/'){res.setHeader('Content-Type','text/html');res.end('<!doctype html><body><pre id="report"></pre><script type="module" src="/bootstrap.js"></script>');return}
 if(url==='/bootstrap.js'){res.setHeader('Content-Type','text/javascript');res.end(bootstrap);return}
 let p=path.resolve(root,'.'+url);if(!p.startsWith(root+path.sep)){res.writeHead(403);res.end();return}
 if(!fs.existsSync(p)&&fs.existsSync(p+'.js'))p+='.js';
 if(!fs.existsSync(p)||!fs.statSync(p).isFile()){res.writeHead(404);res.end();return}
 res.setHeader('Content-Type',p.endsWith('.json')?'application/json':'text/javascript');res.end(fs.readFileSync(p));
});
await new Promise(r=>server.listen(0,'127.0.0.1',r));
const candidates=[process.env.CHROME,'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].filter(Boolean);
const chrome=candidates.find(p=>fs.existsSync(p));
if(!chrome){server.close();throw Error('Chrome/Chromium required; set CHROME to executable')}
const profile=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-browser-'));
let out='',err='';const child=spawn(chrome,['--headless','--no-sandbox','--disable-gpu','--disable-background-networking','--no-first-run','--no-default-browser-check','--user-data-dir='+profile,'--dump-dom','--virtual-time-budget=12000','http://127.0.0.1:'+server.address().port],{stdio:['ignore','pipe','pipe']});
child.stdout.on('data',d=>out+=d);child.stderr.on('data',d=>err+=d);const timer=setTimeout(()=>child.kill('SIGKILL'),40000);
const code=await new Promise(r=>{child.on('error',e=>{err+=e;r(-1)});child.on('exit',r)});clearTimeout(timer);server.close();
try{fs.rmSync(profile,{recursive:true,force:true,maxRetries:3})}catch{}
const m=out.match(/<pre id="report"[^>]*data-done="yes"[^>]*>([\s\S]*?)<\/pre>/);
if(code||!m){console.error(err.slice(-1200));throw Error('browser missing completion report, exit='+code)}
const report=JSON.parse(m[1].replaceAll('&amp;','&').replaceAll('&lt;','<').replaceAll('&gt;','>').replaceAll('&quot;','"'));
console.log(JSON.stringify(report));if(!report.ok||report.count<2)process.exitCode=1;
