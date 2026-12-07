import {spawn} from 'node:child_process';import {mkdtemp,rm} from 'node:fs/promises';import {join} from 'node:path';import {tmpdir} from 'node:os';import {start} from '../server.mjs';
const mode=process.argv[2]||'baseline';if(!['baseline','target'].includes(mode))throw new Error('bad mode');
const dir=await mkdtemp(join(tmpdir(),'workbench-browser-'));const app=await start({stateDir:join(dir,'state')});
try{
 const chrome=process.env.CHROME||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
 const child=spawn(chrome,['--headless=new','--no-sandbox','--disable-gpu','--disable-background-networking','--no-first-run','--user-data-dir='+join(dir,'profile'),'--dump-dom','--virtual-time-budget=10000',app.url+'/tests/'+mode+'.html'],{stdio:['ignore','pipe','pipe']});
 let out='',err='';child.stdout.on('data',c=>out+=c);child.stderr.on('data',c=>err+=c);
 const timer=setTimeout(()=>child.kill('SIGKILL'),30000);
 const code=await new Promise((ok,fail)=>{child.on('error',fail);child.on('exit',ok);});clearTimeout(timer);
 if(code!==0||!out.includes('data-status="pass"')){console.error(out);console.error(err.slice(-2000));throw new Error('browser assertions failed');}
 console.log('BROWSER '+mode+' PASS real Chrome');
}finally{await new Promise(r=>app.server.close(r));await rm(dir,{recursive:true,force:true});}
