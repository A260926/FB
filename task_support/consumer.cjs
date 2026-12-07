'use strict';
// Fixed application caller: uses the public upload service, real parser and disk sinks.
const assert=require('node:assert/strict');
const fs=require('node:fs');const fsp=require('node:fs/promises');
const path=require('node:path');const os=require('node:os');
const {PassThrough,Writable}=require('node:stream');
const {createUploadService}=require('../app/upload-service.cjs');
class Reply extends Writable {
 constructor(){super();this.statusCode=200;this.headers={};this.chunks=[];this.on('error',()=>{});}
 setHeader(k,v){this.headers[k.toLowerCase()]=v;}
 getHeader(k){return this.headers[k.toLowerCase()];}
 _write(c,e,cb){this.chunks.push(Buffer.from(c));cb();}
 get body(){return Buffer.concat(this.chunks);}
}
const deferred=()=>{let resolve;const promise=new Promise(r=>resolve=r);return{promise,resolve};};
const bounded=async p=>{let timer;try{return await Promise.race([p,new Promise((_,r)=>{timer=setTimeout(()=>r(Error('consumer barrier timeout')),6000);})]);}finally{clearTimeout(timer);}};
(async()=>{
 const parent=await fsp.mkdtemp(path.join(os.tmpdir(),'upload-consumer-'));
 const fixture=JSON.parse(await fsp.readFile(path.join(__dirname,'../fixtures/request.json')));
 const body=await fsp.readFile(path.join(__dirname,'../fixtures/two-files.multipart'));
 const request=()=>{const r=new PassThrough({highWaterMark:32});r.headers={'content-type':fixture.contentType};r.on('error',()=>{});return r;};
 try {
  const closeStarted=deferred(),releases=[];let closed=0,timerCancel=0;
  const natural=createUploadService({root:path.join(parent,'natural'),schedule:(fn,ms)=>{assert.equal(ms,100);return()=>{++timerCancel;};},sinkFactory:filename=>{
   const w=fs.createWriteStream(filename,{flags:'wx'}),destroy=w._destroy;
   w._destroy=function(error,cb){releases.push(()=>destroy.call(w,error,cb));if(releases.length===2)closeStarted.resolve();};w.on('close',()=>++closed);return w;
  }});
  const r=request(),res=new Reply();const work=natural.handle(r,res);r.end(body);await bounded(closeStarted.promise);
  assert.equal(natural.status().active,1);assert.equal(closed,0);assert.equal(res.writableFinished,false);
  const stopping=natural.stop({graceMs:100});assert.strictEqual(natural.stop({graceMs:0}),stopping);assert.equal(natural.status().phase,'draining');
  const refused=request(),refusal=new Reply();await bounded(natural.handle(refused,refusal));assert.equal(refusal.statusCode,503);assert.equal(refusal.body.length,0);assert.equal(refusal.getHeader('Connection'),'close');
  assert.equal((await fsp.readdir(path.join(parent,'natural'))).length,1);
  let settled=false;stopping.then(()=>settled=true);await Promise.resolve();assert.equal(settled,false);
  for(const release of releases)release();await bounded(work);const normal=await bounded(stopping);
  assert.equal(normal.forced,0);assert.equal(closed,2);assert.equal(timerCancel,1);assert.deepEqual(natural.status(),{phase:'closed',active:0});
  const receipt=JSON.parse(res.body);assert.equal(res.statusCode,201);for(let i=0;i<2;i++)assert.equal((await fsp.readFile(receipt.files[i].path)).toString('hex'),fixture.files[i].hex);
  const secondWritten=deferred(),errors=[],sinks=[];let fire;
  const forced=createUploadService({root:path.join(parent,'forced'),schedule:(fn,ms)=>{assert.equal(ms,0);fire=fn;return()=>{};},sinkFactory:filename=>{
   const w=fs.createWriteStream(filename,{flags:'wx'}),write=w._write;sinks.push(w);w.on('error',e=>errors.push(e));
   w._write=function(chunk,encoding,cb){write.call(w,chunk,encoding,error=>{cb(error);if(path.basename(filename)==='1')secondWritten.resolve();});};return w;
  }});
  const r2=request(),res2=new Reply(),requestErrors=[];r2.on('error',e=>requestErrors.push(e));
  const work2=forced.handle(r2,res2);r2.write(body.subarray(0,body.indexOf(Buffer.from('\r\n--upload-boundary--'))));await bounded(secondWritten.promise);
  const stop2=forced.stop({graceMs:0});fire();const result=await bounded(stop2);await bounded(work2);
  assert.equal(result.forced,1);assert.equal(forced.status().phase,'closed');assert.equal(forced.status().active,0);assert.equal((await fsp.readdir(path.join(parent,'forced'))).length,0);
  assert.ok(sinks.every(s=>s.closed));assert.ok(errors.length>0);assert.equal(errors[0].code,'UPLOAD_DRAIN_TIMEOUT');assert.strictEqual(errors[0],requestErrors[0]);assert.equal(res2.destroyed,true);assert.notEqual(res2.statusCode,201);
  await fsp.writeFile(path.join(__dirname,'../out/shutdown.json'),JSON.stringify({natural:normal.forced,forced:result.forced,closed:true}));
  console.log('SHUTDOWN_CONSUMER natural=0 forced=1 sinks_closed=true');
 } finally {await fsp.rm(parent,{recursive:true,force:true});}
})().catch(error=>{console.error(error);process.exitCode=1;});
