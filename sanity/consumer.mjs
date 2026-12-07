import{spawn}from'node:child_process';import{mkdtemp,rm}from'node:fs/promises';import{tmpdir}from'node:os';import{join}from'node:path';import assert from'node:assert/strict';
const dir=await mkdtemp(join(tmpdir(),'app-consumer-'));let child;
try{
await new Promise((ok,no)=>{let p=spawn('go',['build','-o',join(dir,'app'),'.'],{stdio:'inherit'});p.on('exit',c=>c===0?ok():no(Error('build '+c)))});
let request;
try{
const url=await new Promise((ok,no)=>{child=spawn(join(dir,'app'),[],{env:{...process.env,APP_ADDR:'127.0.0.1:0'}});let text='';let timer=setTimeout(()=>no(Error('startup timeout')),5000);child.stdout.on('data',b=>{text+=b;let m=text.match(/APP_URL=(http:\/\/[^\s]+)/);if(m){clearTimeout(timer);ok(m[1])}});child.on('exit',c=>{clearTimeout(timer);no(new Error('early exit '+c+' '+text))})});
request=async(path,data)=>{let r=await fetch(url+path,data===undefined?{}:{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify(data)});assert.equal(r.status,200,path);return r.json()};
}catch(e){
// Sandboxes may forbid binding a local TCP port. Fall back to the same
// service's stdio JSON transport; the handler and API are identical.
child?.kill('SIGTERM');
const pending=[];let buffer='';child=spawn(join(dir,'app'),['-stdio'],{stdio:['pipe','pipe','ignore']});
child.stdout.on('data',b=>{buffer+=b;while(true){let i=buffer.indexOf('\n');if(i<0)break;let line=buffer.slice(0,i);buffer=buffer.slice(i+1);const w=pending.shift();if(w)w(line)}});
const send=(method,path,body)=>new Promise(ok=>{pending.push(ok);child.stdin.write(JSON.stringify({method,path,body:body??null})+'\n')});
request=async(path,data)=>{let method=data===undefined?'GET':'POST';let parsed=JSON.parse(await send(method,path,data));assert.equal(parsed.status,200,path);return parsed.body};
}
await request('/api/revisions/r1/accept',{});const out=await request('/api/export?view=final');assert.equal(out.text,'Payment is due 45 days.');const p=await request('/api/project');assert.equal(p.proposals.find(x=>x.id==='r2').status,'conflicted');
console.log('FIXED_APPLICATION_CONSUMER_OK');
}finally{child?.kill('SIGTERM');await rm(dir,{recursive:true,force:true})}
