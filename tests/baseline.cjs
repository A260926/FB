'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');const os=require('node:os');const path=require('node:path');
const {createApplication}=require('../app/server');
(async()=>{
  const dir=fs.mkdtempSync(path.join(os.tmpdir(),'folio-base-'));
  const app=createApplication(path.join(dir,'state.json'));
  try{
    await new Promise(r=>app.server.listen(0,'127.0.0.1',r));
    const base='http://127.0.0.1:'+app.server.address().port;
    const chapters=JSON.parse(fs.readFileSync(path.join(__dirname,'../fixtures/handbook.json')));
    let res=await fetch(base+'/api/jobs',{method:'POST',body:JSON.stringify({chapters})});assert.equal(res.status,202);
    const job=await res.json();const done=await app.jobs.wait(job.id);
    assert.equal(done.state,'completed');assert.equal(done.published,3);assert.equal(done.rendered,3);
    const docs=await (await fetch(base+'/api/documents')).json();assert.equal(docs.length,3);
    assert.match(docs.find(d=>d.id==='intro').html,/欢迎 &lt;团队&gt;/);
    assert.equal(new Set(docs.map(d=>d.revision)).size,3);
    const page=await (await fetch(base+'/pages/release')).text();assert.match(page,/先确认内容，再发布页面/);
    const edit=await (await fetch(base+'/api/documents/release',{method:'PUT',body:JSON.stringify({html:'<p>编辑后的内容</p>'})})).json();assert.equal(edit.revision,4);assert.equal(edit.owner,null);
    assert.equal(app.store.snapshot().jobs[job.id].changes.length,3);
    await app.close();
    const {Store}=require('../app/store');const restored=new Store(path.join(dir,'state.json'));assert.equal(restored.snapshot().documents.release.html,'<p>编辑后的内容</p>');
    console.log('FOLIO_BASELINE_OK rendered=3 published=3 editedRevision=4 persisted=true');
  }finally{await app.close();fs.rmSync(dir,{recursive:true,force:true});}
})().catch(e=>{console.error(e);process.exitCode=1;});
