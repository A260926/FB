import fs from 'node:fs';import path from 'node:path';import http from 'node:http';import os from 'node:os';import {spawn} from 'node:child_process';import {build} from './build.mjs';
const mode=process.argv[2]||'baseline';if(!['baseline','target','demo'].includes(mode))throw Error('baseline|target|demo');
if(mode==='target'&&!fs.existsSync('test/fold-editor.mjs')){console.error('Missing required test/fold-editor.mjs');process.exit(2)}
build();const map=JSON.parse(fs.readFileSync('support/import-map.json'));let report;const root=process.cwd();
const server=http.createServer(async(req,res)=>{const url=new URL(req.url,'http://localhost');
 if(url.pathname==='/report'&&req.method==='POST'){let b='';for await(const c of req)b+=c;report=JSON.parse(b);res.end('saved');return}
 if(url.pathname==='/'){res.setHeader('Content-Type','text/html');res.end(`<meta charset="utf-8"><style>body{font:14px sans-serif}.cm-editor{border:1px solid #888;margin:8px;min-height:160px}.cm-scroller{max-height:360px}button{margin:4px}</style><h1>Fold preview workspace</h1><div id="toolbar"></div><div id="host"></div><pre id="result">running</pre><script type="importmap">${JSON.stringify(map)}</script><script type="module">import {main} from '/support/page.mjs';main('${mode}')</script>`);return}
 const rel=decodeURIComponent(url.pathname).slice(1);let f=path.resolve(root,rel);if(!f.startsWith(root+path.sep)){res.writeHead(403).end();return}
 if(rel.startsWith('src/'))f=path.resolve(root,'.build',rel.endsWith('.js')?rel:rel+'.js');
 if(!fs.existsSync(f)||!fs.statSync(f).isFile()){res.writeHead(404).end('missing '+rel);return}
 res.setHeader('Content-Type',/\.(m?js)$/.test(f)?'text/javascript':f.endsWith('.json')?'application/json':'text/plain');res.end(fs.readFileSync(f))});
await new Promise(r=>server.listen(0,'127.0.0.1',r));const url=`http://127.0.0.1:${server.address().port}/`;
if(mode==='demo'){console.log(url);process.on('SIGINT',()=>server.close())}else{
 const chrome=[process.env.CHROME_BIN,'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser'].find(p=>p&&fs.existsSync(p));if(!chrome){server.close();throw Error('Set CHROME_BIN to a Chrome/Chromium executable')}
 const profile=fs.mkdtempSync(path.join(os.tmpdir(),'fold-browser-'));const child=spawn(chrome,['--headless','--no-sandbox','--disable-gpu','--single-process','--no-zygote','--disable-dev-shm-usage','--no-first-run',`--user-data-dir=${profile}`,'--dump-dom','--timeout=18000','--virtual-time-budget=8000',url],{stdio:['ignore','pipe','pipe']});
 let err='',dom='';child.stdout.on('data',c=>dom+=c);child.stderr.on('data',c=>err+=c);const timer=setTimeout(()=>child.kill('SIGKILL'),25000);
 const code=await new Promise((resolve,reject)=>{child.on('error',reject);child.on('close',resolve)});clearTimeout(timer);server.close();fs.rmSync(profile,{recursive:true,force:true});
 if(!report?.ok||code!==0){console.error(JSON.stringify({code,report,dom,stderr:err.slice(-2500)},null,2));process.exitCode=1}else{for(const line of report.lines)console.log(line);console.log('BROWSER_ASSERTIONS',report.count)}
}
