'use strict';
const path = require('node:path');
const {randomUUID} = require('node:crypto');
const workerpool = require('../vendor/workerpool/src');
class JobService {
  constructor(store, options={}) {
    this.store=store;
    this.pool=workerpool.pool(path.join(__dirname,'render-worker.js'), {workerType:'thread',maxWorkers:2});
    this.publish=options.publish || ((id,page)=>store.publish(id,page));
    this.active=new Map();
    // No process survives a restart. Keep published pages and history available.
    for (const job of Object.values(store.snapshot().jobs)) {
      if (job.state==='running') { job.state='interrupted'; store.saveJob(job); }
    }
  }
  list() { return Object.values(this.store.snapshot().jobs); }
  get(id) { return this.store.snapshot().jobs[id] || null; }
  start(chapters) {
    if (!Array.isArray(chapters)||!chapters.length) throw new Error('chapters required');
    const names=new Set();
    for (const c of chapters) {
      if (!c || !/^[a-z][a-z0-9-]*$/.test(c.id) || names.has(c.id) || typeof c.title!=='string' || !Array.isArray(c.paragraphs) || c.paragraphs.some(p=>typeof p!=='string')) throw new Error('invalid chapters');
      names.add(c.id);
    }
    const job={id:randomUUID(),state:'running',total:chapters.length,rendered:0,published:0,changes:[],error:null};
    this.store.saveJob(job);
    const running={tail:Promise.resolve(),task:null,done:null};
    this.active.set(job.id,running);
    running.task=this.pool.exec('render',[chapters], {on:event=>{
      if (event.kind!=='page') return;
      running.tail=running.tail.then(async()=>{
        const change=await this.publish(job.id,event.page);
        job.changes.push(change);
        job.rendered=event.ordinal;
        job.published=job.changes.length;
        this.store.saveJob(job);
      });
    }});
    running.done=Promise.resolve(running.task).then(async result=>{
      await running.tail;
      job.rendered=result.rendered;
      job.state='completed';
      this.store.saveJob(job);
      return this.get(job.id);
    },async error=>{
      await running.tail.catch(()=>{});
      job.state='failed'; job.error=error.message;
      this.store.saveJob(job);
      return this.get(job.id);
    }).finally(()=>this.active.delete(job.id));
    return this.get(job.id);
  }
  async wait(id) {
    const run=this.active.get(id);
    return run ? run.done : this.get(id);
  }
  async close() {
    await Promise.all([...this.active.values()].map(r=>r.done));
    await this.pool.terminate();
  }
}
module.exports={JobService};
