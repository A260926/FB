const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),cp=require('node:child_process'),{pathToFileURL}=require('node:url');
async function main(){
 const root=path.resolve(__dirname,'..'),mode=process.argv[2];
 if(!['baseline','target'].includes(mode))throw Error('baseline or target required');
 const file=mode==='baseline'?'task_support/baseline.mjs':'test/mixed-separators.mjs';
 if(!fs.existsSync(path.join(root,file)))throw Error('missing '+file);
 const groups=mode==='baseline'?['ordinary']:['serialization','edits','history','linked'];
 const work=fs.mkdtempSync(path.join(os.tmpdir(),'runtime-browser-'));
 let browser;const pending=new Map();let sequence=0,buffer='',stderr='',runtimeError='';
 const failPending=e=>{for(const item of pending.values())item.reject(e);pending.clear();};
 try{
  const chrome=require('./browser.cjs').resolve(root,work),href=f=>pathToFileURL(path.join(root,f)).href;
  const html=`<!doctype html><link rel="stylesheet" href="${href('lib/codemirror.css')}"><style>.CodeMirror{font:16px monospace;width:600px;height:240px}</style><pre id="task-result">PENDING</pre><script type="module">
const output=document.getElementById('task-result');
try {const {default:CodeMirror}=await import(${JSON.stringify(href('src/codemirror.js'))});const suite=await import(${JSON.stringify(href(file))});
 const counts={};for(const name of ${JSON.stringify(groups)}){if(typeof suite[name]!=='function')throw Error('missing group '+name);let count=0;const check=(ok,message)=>{count++;if(!ok)throw Error(message||'check failed')};const ret=await suite[name]({CodeMirror,check});if(ret&&ret.skip)throw Error('skip '+name);if(count<4)throw Error('insufficient assertions '+name);counts[name]=count;}
 output.textContent='TASK_RESULT:'+JSON.stringify({ok:true,counts});
}catch(e){output.textContent='TASK_RESULT:'+JSON.stringify({ok:false,error:e.stack||String(e)});}
</script>`;
  const page=path.join(work,'runner.html');fs.writeFileSync(page,html);
  browser=cp.spawn(chrome,['--headless','--no-sandbox','--disable-gpu','--no-first-run','--no-default-browser-check','--disable-background-networking','--allow-file-access-from-files','--user-data-dir='+path.join(work,'profile'),'--remote-debugging-pipe','about:blank'],{stdio:['ignore','ignore','pipe','pipe','pipe']});
  browser.stderr.on('data',b=>{stderr+=b.toString();if(stderr.length>20000)stderr=stderr.slice(-20000)});
  browser.on('error',failPending);browser.on('exit',(code,signal)=>failPending(Error('browser exited before response: '+code+' '+signal+' '+stderr.slice(-1200))));
  browser.stdio[4].on('data',b=>{buffer+=b.toString();let boundary;while((boundary=buffer.indexOf('\0'))>=0){const raw=buffer.slice(0,boundary);buffer=buffer.slice(boundary+1);if(!raw)continue;let message;try{message=JSON.parse(raw)}catch(e){failPending(e);return}if(message.method==='Runtime.exceptionThrown')runtimeError=message.params?.exceptionDetails?.exception?.description||message.params?.exceptionDetails?.text||'';const item=pending.get(message.id);if(item){pending.delete(message.id);message.error?item.reject(Error(JSON.stringify(message.error))):item.resolve(message.result)}}});
  const call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{const id=++sequence;pending.set(id,{resolve,reject});browser.stdio[3].write(JSON.stringify({id,method,params,...(sessionId?{sessionId}:{})})+'\0')});
  const {targetId}=await call('Target.createTarget',{url:'about:blank'}),{sessionId}=await call('Target.attachToTarget',{targetId,flatten:true});
  await call('Page.enable',{},sessionId);await call('Runtime.enable',{},sessionId);await call('Page.navigate',{url:pathToFileURL(page).href},sessionId);
  let result;const deadline=Date.now()+30000;
  while(Date.now()<deadline){
   const response=await call('Runtime.evaluate',{expression:'document.getElementById("task-result")?.textContent||""',returnByValue:true},sessionId),text=response.result?.value||'';
   if(text.startsWith('TASK_RESULT:')){result=JSON.parse(text.slice('TASK_RESULT:'.length));break;}
   await new Promise(resolve=>setTimeout(resolve,25));
  }
  if(!result)throw Error('browser did not produce TASK_RESULT within 30 seconds'+(runtimeError?' '+runtimeError:'')+' '+stderr.slice(-1200));
  console.log(JSON.stringify({mode,...result}));if(!result.ok)process.exitCode=1;
 }finally{
  if(browser&&browser.exitCode===null&&browser.signalCode===null){browser.kill('SIGTERM');await Promise.race([new Promise(resolve=>browser.once('exit',resolve)),new Promise(resolve=>setTimeout(resolve,3000))]);if(browser.exitCode===null&&browser.signalCode===null)browser.kill('SIGKILL');}
  fs.rmSync(work,{recursive:true,force:true});
 }
}
main().catch(error=>{console.error(error.stack||error);process.exitCode=1;});
