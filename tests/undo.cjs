'use strict';
const fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {Store}=require('../app/store');
const {JobService}=require('../app/jobs');

const chapters=[
  {id:'one',title:'第一章',paragraphs:['初版内容']},
  {id:'two',title:'第二章',paragraphs:['初版内容']},
  {id:'three',title:'第三章',paragraphs:['初版内容']},
];

function tempFile(){
  const dir=fs.mkdtempSync(path.join(os.tmpdir(),'folio-undo-'));
  return {dir,file:path.join(dir,'state.json')};
}
// A confirmable barrier: `entered` resolves when the worker reaches the gated
// point, `gate` stays open until the test explicitly releases it.
function barrier(){
  let enter,release;
  const entered=new Promise(resolve=>{enter=resolve;});
  const gate=new Promise(resolve=>{release=resolve;});
  return {entered,gate,enter,release};
}
const same=(a,b)=>JSON.stringify(a)===JSON.stringify(b);

// Undo requested while an async publish adapter is still in flight.
async function running(check){
  const {dir,file}=tempFile();
  const store=new Store(file);
  const b=barrier();let calls=0;
  const jobs=new JobService(store,{publish:async(id,page)=>{
    if(++calls===1){b.enter();await b.gate;}
    return store.publish(id,page);
  }});
  try{
    const job=jobs.start(chapters);
    await b.entered;
    const undoP=jobs.undo(job.id);
    let state='';
    for(let i=0;i<500;i++){
      state=jobs.get(job.id).state;
      if(state==='undoing')break;
      await new Promise(r=>setImmediate(r));
    }
    check(state==='undoing','任务在异步发布未完成时进入 undoing');
    let settled=false;undoP.then(()=>{settled=true;});
    await new Promise(r=>setImmediate(r));
    check(settled===false,'已接纳的发布收完前撤回不落地');
    b.release();
    const undone=await undoP;
    check(undone.state==='undone','撤回成功后状态为 undone');
    check(undone.published===0,'published 归零');
    check(undone.total===chapters.length,'total 作为历史保留');
    check(Array.isArray(undone.changes)&&undone.changes.length===1,'只记录屏障前已接纳的一页');
    await jobs.wait(job.id);
    check(Object.keys(store.snapshot().documents).length===0,'已落地页被补偿，后续页不再接纳');
    check(jobs.get(job.id).state==='undone','worker 的迟到完成不能改回撤回状态');

    // A publish adapter failure mid-batch: pages already landed still get compensated.
    const second=tempFile();
    const s2=new Store(second.file);
    let n=0;
    const j2=new JobService(s2,{publish:async(id,page)=>{
      if(++n===2)throw new Error('publish boom');
      return s2.publish(id,page);
    }});
    try{
      const failed=j2.start(chapters);
      const fin=await j2.wait(failed.id);
      check(fin.state==='failed','发布适配器报错时任务失败');
      check(fin.changes.length===1,'失败前已有一页落地');
      const u=await j2.undo(failed.id);
      check(u.state==='undone'&&u.published===0,'failed 任务仍可撤回');
      check(Object.keys(s2.snapshot().documents).length===0,'worker 失败不跳过对落地页的补偿');
    }finally{await j2.close();fs.rmSync(second.dir,{recursive:true,force:true});}
  }finally{b.release();await jobs.close();fs.rmSync(dir,{recursive:true,force:true});}
}

// Any edited or deleted page blocks the whole batch and changes nothing.
async function conflict(check){
  const {dir,file}=tempFile();
  const store=new Store(file);
  const jobs=new JobService(store);
  try{
    store.edit('one','批次之前就存在的页面');
    const job=jobs.start(chapters);
    await jobs.wait(job.id);
    // Simulate a manual edit and a manual delete after publication.
    store.edit('two','用户手动改过');
    store.transaction(s=>{delete s.documents.three;});
    const before=structuredClone(store.snapshot().documents);
    const revBefore=store.snapshot().revision;
    const result=await jobs.undo(job.id);
    check(result.state==='undo-conflict','被编辑/删除时任务成为 undo-conflict');
    check(same(result.conflicts,['three','two']),'冲突页按 id 排序: '+result.conflicts.join(','));
    check(store.snapshot().revision===revBefore,'冲突不产生任何文档版本');
    check(same(store.snapshot().documents,before),'冲突时整批页面保持不变');
    const again=await jobs.undo(job.id);
    check(again.state==='undo-conflict'&&same(again.conflicts,['three','two']),'重复请求保持同一冲突结果');
    check(store.snapshot().revision===revBefore,'重复冲突请求不增加版本');
  }finally{await jobs.close();fs.rmSync(dir,{recursive:true,force:true});}
}

// Two batches overwrite each other; undo results stay idempotent across restarts.
async function repeat(check){
  const {dir,file}=tempFile();
  const store=new Store(file);
  const jobs=new JobService(store);
  try{
    store.edit('one','第一批之前的手工页面');
    const batch1=jobs.start(chapters);
    await jobs.wait(batch1.id);
    const batch2Chapters=chapters.map(c=>({id:c.id,title:c.title,paragraphs:['第二批覆盖内容 '+c.id]}));
    const batch2=jobs.start(batch2Chapters);
    await jobs.wait(batch2.id);
    const docs=store.snapshot().documents;
    check(docs.one.owner===batch2.id&&docs.three.owner===batch2.id,'第二批覆盖第一批的页面');

    const old=await jobs.undo(batch1.id);
    check(old.state==='undo-conflict','被覆盖的旧批次无法回退');
    check(same(old.conflicts,['one','three','two']),'旧批次冲突页按 id 排序');
    check(store.snapshot().documents.one.html===docs.one.html,'失败的回退不改动任何页面');

    const revNow=store.snapshot().revision;
    const undone=await jobs.undo(batch2.id);
    check(undone.state==='undone'&&undone.published===0,'新批次撤回成功且发布数归零');
    check(undone.changes.length===chapters.length&&undone.total===chapters.length,'changes 与 total 作为历史保留');
    const after=store.snapshot().documents;
    check(after.one.owner===batch1.id,'恢复后的页面归还原 owner');
    check(after.one.revision>revNow,'恢复已存在页面分配新的递增 revision');
    check(after.two.owner===batch1.id&&after.three.owner===batch1.id,'恢复到第一批发布的内容');

    const revAfter=store.snapshot().revision;
    const again=await jobs.undo(batch2.id);
    check(again.state==='undone','并发/重复撤回得到同一 undone 结果');
    check(store.snapshot().revision===revAfter,'重复撤回不产生额外文档版本');
    const oldAgain=await jobs.undo(batch1.id);
    check(oldAgain.state==='undo-conflict','旧批次在新批次撤回后仍保持冲突');

    // Restart: history, undone state, conflict and idempotency all survive.
    await jobs.close();
    const reopened=new Store(file);
    const jobs2=new JobService(reopened);
    try{
      const got=jobs2.get(batch2.id);
      check(got.state==='undone'&&got.published===0&&got.changes.length===3,'撤回状态与历史在重启后保持一致');
      const r1=await jobs2.undo(batch2.id);
      check(r1.state==='undone'&&reopened.snapshot().revision===revAfter,'重启后重复撤回幂等且无新版本');
      const r2=await jobs2.undo(batch1.id);
      check(r2.state==='undo-conflict'&&same(r2.conflicts,['one','three','two']),'重启后冲突结果保持');
    }finally{await jobs2.close();}

    // A running job left in the file becomes interrupted on restart and can still be undone.
    const interrupted=tempFile();
    let s=new Store(interrupted.file);
    let j=new JobService(s);
    const job=j.start(chapters);
    await j.wait(job.id);
    const jdoc=s.snapshot().jobs[job.id];jdoc.state='running';s.saveJob(jdoc);
    await j.close();
    s=new Store(interrupted.file);
    j=new JobService(s);
    try{
      check(j.get(job.id).state==='interrupted','重启把 running 标记为 interrupted');
      const u=await j.undo(job.id);
      check(u.state==='undone'&&u.published===0,'interrupted 任务重启后仍可撤回');
      check(Object.keys(s.snapshot().documents).length===0,'interrupted 批次页面全部回退');
    }finally{await j.close();fs.rmSync(interrupted.dir,{recursive:true,force:true});}
  }finally{await jobs.close();fs.rmSync(dir,{recursive:true,force:true});}
}

module.exports={running,conflict,repeat};
