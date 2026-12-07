'use strict';
const assert=require('node:assert/strict');const fs=require('node:fs');const path=require('node:path');const os=require('node:os');
const {createApplication}=require('../app/server');
async function open(options){const dir=fs.mkdtempSync(path.join(os.tmpdir(),'folio-contract-'));const file=path.join(dir,'state.json');const app=createApplication(file,options);await new Promise(r=>app.server.listen(0,'127.0.0.1',r));const base='http://127.0.0.1:'+app.server.address().port;return {app,dir,file,async call(url,method='GET',body){const r=await fetch(base+url,{method,body:body===undefined?undefined:JSON.stringify(body)});return {code:r.status,data:await r.json()};},async close(){await app.close();fs.rmSync(dir,{recursive:true,force:true});}};}
const chapters=[{id:'one',title:'第一章',paragraphs:['新页面']},{id:'two',title:'第二章',paragraphs:['新页面']}];
(async()=>{
 let x=await open();
 try{
  await x.call('/api/documents/one','PUT',{html:'原页面'});
  let start=await x.call('/api/jobs','POST',{chapters});assert.equal(start.code,202);await x.app.jobs.wait(start.data.id);
  const before=x.app.store.snapshot();const url='/api/jobs/'+start.data.id+'/undo';
  const responses=await Promise.all([x.call(url,'POST',{}),x.call(url,'POST',{})]);
  for(const r of responses){assert.equal(r.code,200);assert.equal(r.data.state,'undone');assert.equal(r.data.published,0);assert.equal(r.data.changes.length,2);}
  const after=x.app.store.snapshot();assert.equal(after.documents.one.html,'原页面');assert.equal(after.documents.one.owner,null);assert(after.documents.one.revision>before.revision);assert.equal(after.documents.two,undefined);
  const rev=after.revision;assert.equal((await x.call(url,'POST',{})).code,200);assert.equal(x.app.store.snapshot().revision,rev);
  assert.equal((await x.call('/api/jobs/missing/undo','POST',{})).code,404);
  await x.app.close();
  const reopened=createApplication(x.file);await new Promise(r=>reopened.server.listen(0,'127.0.0.1',r));
  try{const r=await fetch('http://127.0.0.1:'+reopened.server.address().port+url,{method:'POST'});assert.equal(r.status,200);assert.equal((await r.json()).state,'undone');assert.equal(reopened.store.snapshot().revision,rev);}finally{await reopened.close();}
 }finally{await x.close();}
 x=await open();
 try{
  const started=await x.call('/api/jobs','POST',{chapters});await x.app.jobs.wait(started.data.id);
  await x.call('/api/documents/two','PUT',{html:'用户后改'});
  const before=x.app.store.snapshot().documents;
  const r=await x.call('/api/jobs/'+started.data.id+'/undo','POST',{});
  assert.equal(r.code,409);assert.equal(r.data.state,'undo-conflict');assert.deepEqual(r.data.conflicts,['two']);assert.deepEqual(x.app.store.snapshot().documents,before);
 }finally{await x.close();}
 let enter,release;const entered=new Promise(r=>enter=r);const gate=new Promise(r=>release=r);let calls=0;let store;
 x=await open({publish:async(id,page)=>{if(++calls===1){enter();await gate;}return store.publish(id,page);}});store=x.app.store;
 try{
  const j=await x.call('/api/jobs','POST',{chapters});await entered;
  let settled=false;const undo=x.call('/api/jobs/'+j.data.id+'/undo','POST',{}).then(r=>{settled=true;return r;});
  // Confirm the service has entered undoing through its observable API.
  let state='';for(let i=0;i<500;i++){state=(await x.call('/api/jobs/'+j.data.id)).data.state;if(state==='undoing')break;await new Promise(r=>setImmediate(r));}
  assert.equal(state,'undoing');assert.equal(settled,false);release();
  const result=await undo;assert.equal(result.code,200);assert.equal(result.data.state,'undone');assert.equal(result.data.published,0);
  await x.app.jobs.wait(j.data.id);assert.equal(Object.keys(store.snapshot().documents).length,0);assert.equal(x.app.jobs.get(j.data.id).state,'undone');
 }finally{release();await x.close();}
 console.log('FOLIO_UNDO_CONSUMER_OK');
})().catch(e=>{console.error(e);process.exitCode=1;});
