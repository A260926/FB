import{spawn}from'node:child_process';import{mkdtemp,rm}from'node:fs/promises';import{tmpdir}from'node:os';import{join}from'node:path';import assert from'node:assert/strict';
const dir=await mkdtemp(join(tmpdir(),'app-consumer-'));let child;
try{await new Promise((ok,no)=>{let p=spawn('go',['build','-o',join(dir,'app'),'.'],{stdio:'inherit'});p.on('exit',c=>c===0?ok():no(Error('build '+c)))});
child=spawn(join(dir,'app'),[],{env:{...process.env,APP_ADDR:'127.0.0.1:0'}});let url=await new Promise((ok,no)=>{let text='';let timer=setTimeout(()=>no(Error('startup timeout')),5000);child.stdout.on('data',b=>{text+=b;let m=text.match(/APP_URL=(http:\/\/[^\s]+)/);if(m){clearTimeout(timer);ok(m[1])}});child.on('exit',c=>{clearTimeout(timer);no(Error('early exit '+c))})});
const request=async(path,data)=>{let r=await fetch(url+path,data===undefined?{}:{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify(data)});assert.equal(r.status,200,path);return r.json()};
await request('/api/revisions/r1/accept',{});const out=await request('/api/export?view=final');assert.equal(out.text,'Payment is due 45 days.');const p=await request('/api/project');assert.equal(p.proposals.find(x=>x.id==='r2').status,'conflicted');
console.log('FIXED_APPLICATION_CONSUMER_OK');
}finally{child?.kill('SIGTERM');await rm(dir,{recursive:true,force:true})}
