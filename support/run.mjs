import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import http from 'node:http';
import {fileURLToPath,pathToFileURL} from 'node:url';
import {createRequire} from 'node:module';
import {spawnSync} from 'node:child_process';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const require=createRequire(import.meta.url);
const ts=require(path.join(root,'vendor/typescript/typescript.js'));
const temp=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-browser-'));
const files=[];
function walk(p){for(const e of fs.readdirSync(p,{withFileTypes:true})){if(e.name==='tests'||e.name==='test')continue;const f=path.join(p,e.name);if(e.isDirectory())walk(f);else if(/\.(?:js|ts)$/.test(e.name)&&!e.name.endsWith('.d.ts'))files.push(f);}}
walk(path.join(root,'src'));
let bundle='const modules=Object.create(null),cache=Object.create(null);\n';
for(const f of files){const id='/'+path.relative(root,f).split(path.sep).join('/');
 const output=ts.transpileModule(fs.readFileSync(f,'utf8'),{fileName:f,compilerOptions:{target:ts.ScriptTarget.ES2020,module:ts.ModuleKind.CommonJS,experimentalDecorators:false,esModuleInterop:true}}).outputText;
 bundle+='modules['+JSON.stringify(id)+']=function(module,exports,require){\n'+output+'\n};\n';}
bundle+=String.raw`
function resolve(spec,from){let p=spec.startsWith('shared/')?'/src/'+spec:spec.startsWith('/')?spec:from.slice(0,from.lastIndexOf('/')+1)+spec;
 const normalized=[];for(const n of p.split('/')){if(n==='..')normalized.pop();else if(n&&n!=='.')normalized.push(n);}p='/'+normalized.join('/');
 for(const q of [p,p+'.js',p+'.ts',p+'/index.js',p+'/index.ts',p.replace(/\.js$/,'.ts')])if(modules[q])return q;
 throw Error('Unresolved '+spec+' from '+from);}
function load(spec,from='/entry.js'){const id=resolve(spec,from);if(cache[id])return cache[id].exports;const m=cache[id]={exports:{}};modules[id](m,m.exports,s=>load(s,id));return m.exports;}
window.appRequire=load;
`;
fs.writeFileSync(path.join(temp,'bundle.js'),bundle);
for(const file of ['browser-case.js','demo.js','index.html'])fs.copyFileSync(path.join(root,'support',file),path.join(temp,file));
const cleanup=()=>fs.rmSync(temp,{recursive:true,force:true});
if(process.argv.includes('--serve')){
 const server=http.createServer((req,res)=>{const name=req.url.split('?')[0]==='/'?'index.html':req.url.split('?')[0].slice(1);if(!['index.html','bundle.js','browser-case.js','demo.js'].includes(name)){res.writeHead(404);return res.end();}res.setHeader('Content-Type',name.endsWith('.js')?'text/javascript':'text/html; charset=utf-8');res.end(fs.readFileSync(path.join(temp,name)));});
 server.listen(Number(process.env.PORT||4173),'127.0.0.1',()=>console.log('Demo http://127.0.0.1:'+server.address().port));
 for(const sig of ['SIGINT','SIGTERM'])process.on(sig,()=>server.close(()=>{cleanup();process.exit(0);}));
}else{
 const candidates=[process.env.CHROME_BIN,'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].filter(Boolean);
 const chrome=candidates.find(f=>fs.existsSync(f));
 try{
  if(!chrome)throw Error('Set CHROME_BIN to an installed Chrome/Chromium executable');
  const result=spawnSync(chrome,['--headless=new','--no-sandbox','--disable-gpu','--disable-background-networking','--disable-extensions','--no-first-run','--no-default-browser-check','--allow-file-access-from-files','--user-data-dir='+path.join(temp,'profile'),'--virtual-time-budget=6000','--dump-dom',pathToFileURL(path.join(temp,'index.html')).href],{encoding:'utf8',timeout:30000,maxBuffer:8*1024*1024});
  if(result.error)throw result.error;
  const match=result.stdout?.match(/<pre id="results"[^>]*>([\s\S]*?)<\/pre>/);
  const decoded=(match?.[1]||'').replaceAll('&gt;','>').replaceAll('&lt;','<').replaceAll('&amp;','&');
  console.log(decoded);
  if(result.status!==0||!decoded.includes('BASELINE PASS')||decoded.includes('FAIL')){console.error('Chrome status='+result.status+' signal='+result.signal);console.error(result.stderr?.slice(-3500));process.exitCode=1;}
 }finally{cleanup();}
}
