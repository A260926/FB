import {server}from './server.mjs';import {fileURLToPath}from 'node:url';import {spawn}from 'node:child_process';
import {mkdtemp,rm,access,mkdir,writeFile}from 'node:fs/promises';import os from 'node:os';import path from 'node:path';
const root=fileURLToPath(new URL('../',import.meta.url)).replace(/\/$/,''),mode=process.argv[2];if(!['baseline','target'].includes(mode))throw Error('use baseline or target');
if(mode==='target')for(const f of ['tests/linked-history.browser.js','examples/linked-replay.js'])await access(path.join(root,f));
const browser=process.env.CHROME_BIN||'chromium',profile=await mkdtemp(path.join(os.tmpdir(),'linked-browser-')),s=server(root);await new Promise(r=>s.listen(0,'127.0.0.1',r));
try{
 const url=`http://127.0.0.1:${s.address().port}/support/browser.html?mode=${mode}`;
 const child=spawn(browser,['--headless','--no-sandbox','--disable-gpu','--single-process','--no-zygote','--disable-dev-shm-usage','--disable-background-networking','--disable-component-update','--no-first-run',`--user-data-dir=${profile}`,'--dump-dom','--virtual-time-budget=10000',url],{stdio:['ignore','pipe','pipe']});
 let output='',stderr='';child.stdout.on('data',c=>output+=c);child.stderr.on('data',c=>stderr+=c);const timer=setTimeout(()=>child.kill('SIGKILL'),30000);
 let exit;try{exit=await new Promise((resolve,reject)=>{child.on('error',reject);child.on('close',resolve);});}finally{clearTimeout(timer);}
 const match=output.match(/<pre id="report">([^<]+)<\/pre>/);if(exit!==0||!match)throw Error('Browser did not finish: '+exit+' '+stderr.slice(-1800));
 const report=JSON.parse(Buffer.from(match[1],'base64').toString());if(!report.ok||report.checks<1)throw Error(JSON.stringify(report));
 await mkdir(path.join(root,'output'),{recursive:true});await writeFile(path.join(root,'output',mode+'.json'),JSON.stringify(report,null,2)+'\n');
 console.log('CHECK_'+mode.toUpperCase()+'_ASSERTIONS='+report.checks);console.log(JSON.stringify(report.details));
}finally{await new Promise(r=>s.close(r));await rm(profile,{recursive:true,force:true});}
