import http from 'node:http';
import {spawn} from 'node:child_process';
import {mkdtemp,readFile,writeFile,mkdir,rm,stat} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {resolve,extname,sep} from 'node:path';
const [page='index.html',name='manual']=process.argv.slice(2);
if(!/^[a-z][a-z0-9-]*$/.test(name)) throw Error('InvalidReportName');
const root=process.cwd(), output=resolve('reports',name+'.json');
await mkdir('reports',{recursive:true}); await rm(output,{force:true});
const profile=await mkdtemp(resolve(tmpdir(),'workbench-chrome-'));
const types={'.html':'text/html','.js':'text/javascript','.mjs':'text/javascript','.json':'application/json','.css':'text/css','.svg':'image/svg+xml'};
let complete,child,timer,finished=false;
const result=new Promise(r=>complete=r);
const server=http.createServer(async(req,res)=>{
 try {
  if(req.url==='/__result'&&req.method==='POST') {
   let body='';for await(const chunk of req){body+=chunk;if(body.length>1e6) throw Error('ResultTooLarge');}
   const report=JSON.parse(body); res.end('ok');if(!finished){finished=true;complete(report);}return;
  }
  const path=resolve(root,'.'+decodeURIComponent(new URL(req.url,'http://localhost').pathname));
  if(!path.startsWith(root+sep)){res.writeHead(403);res.end();return;}
  const actual=(await stat(path)).isDirectory()?resolve(path,'index.html'):path;
  res.setHeader('Content-Type',types[extname(actual)]??'application/octet-stream');res.end(await readFile(actual));
 }catch(e){res.writeHead(404);res.end(String(e));}
});
try {
 await new Promise((r,j)=>{server.once('error',j);server.listen(0,'127.0.0.1',r);});
 const port=server.address().port;
 const chrome=process.env.CHROME??'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
 child=spawn(chrome,[...(process.env.CHROME_SINGLE_PROCESS==='1'?['--single-process','--in-process-gpu','--no-zygote']:[]),'--headless=new','--no-sandbox','--disable-gpu','--disable-background-networking','--no-first-run','--no-default-browser-check','--no-proxy-server','--user-data-dir='+profile,`http://127.0.0.1:${port}/${page}`],{stdio:['ignore','ignore','pipe']});
 let stderr='';child.stderr.on('data',x=>{stderr=(stderr+x).slice(-4000);});
 child.once('error',e=>complete({failures:[String(e)]}));
 child.once('exit',(code,signal)=>{if(!finished) complete({failures:[`ChromeExit code=${code} signal=${signal}`,stderr]});});
 timer=setTimeout(()=>complete({failures:['BrowserTimeout',stderr]}),25000);
 const report=await result;await writeFile(output,JSON.stringify(report,null,2)+'\n');
 if(report.suite!==name||!(report.tests>0)||!(report.assertions>0)||report.skipped!==0||!Array.isArray(report.failures)||report.failures.length) {
  console.error(JSON.stringify(report));process.exitCode=1;
 } else console.log(`PASS ${name} tests=${report.tests} assertions=${report.assertions} skipped=0`);
} finally {
 clearTimeout(timer);child?.kill('SIGTERM');if(child?.exitCode===null) await new Promise(r=>{child.once('exit',r);setTimeout(()=>{child.kill('SIGKILL');r();},2000).unref();});
 server.closeAllConnections();await new Promise(r=>server.close(r));await rm(profile,{recursive:true,force:true,maxRetries:5,retryDelay:100});
}
