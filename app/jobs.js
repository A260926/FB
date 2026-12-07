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
    this.undoing=new Map();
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
    const running={tail:Promise.resolve(),task:null,done:null,failed:null};
    this.active.set(job.id,running);
    running.task=this.pool.exec('render',[chapters], {on:event=>{
      if (event.kind!=='page') return;
      // An undo stops new pages from being admitted; already admitted async
      // publishes are still awaited by the tail before compensation runs.
      if (this.undoing.has(job.id)||running.failed) return;
      running.tail=running.tail.then(async()=>{
        if (running.failed) return;
        let change;
        try {
          change=await this.publish(job.id,event.page);
        } catch(error) {
          // A failed publish ends the batch, but pages already landed stay in
          // job.changes so an undo can still compensate them.
          running.failed=error;
          return;
        }
        job.changes.push(change);
        job.rendered=event.ordinal;
        job.published=job.changes.length;
        // Re-read before saving so a late publish cannot overwrite undoing.
        const latest=this.get(job.id);
        latest.changes=job.changes;
        latest.rendered=job.rendered;
        latest.published=job.published;
        this.store.saveJob(latest);
      });
    }});
    running.done=Promise.resolve(running.task).then(async result=>{
      await running.tail;
      // Undo won the race: never overwrite undoing/undone/undo-conflict.
      if (this.undoing.has(job.id)) return this.get(job.id);
      if (running.failed) {
        job.state='failed'; job.error=running.failed.message;
      } else {
        job.rendered=result.rendered;
        job.state='completed';
      }
      this.store.saveJob(job);
      return this.get(job.id);
    },async error=>{
      await running.tail.catch(()=>{});
      if (!this.undoing.has(job.id)) {
        job.state='failed'; job.error=error.message;
        this.store.saveJob(job);
      }
      return this.get(job.id);
    }).finally(()=>this.active.delete(job.id));
    return this.get(job.id);
  }
  async wait(id) {
    const run=this.active.get(id);
    return run ? run.done : this.get(id);
  }
  undo(id) {
    const persisted=this.get(id);
    if (!persisted) return Promise.resolve(null);
    // Terminal undo results are stable: repeats return the same document
    // without creating another revision.
    if (persisted.state==='undone'||persisted.state==='undo-conflict') return Promise.resolve(persisted);
    const inFlight=this.undoing.get(id);
    if (inFlight) return inFlight;
    const run=this.active.get(id);
    const undo=this.#beginUndo(id,run);
    this.undoing.set(id,undo);
    undo.finally(()=>this.undoing.delete(id));
    this.#markUndoing(id);
    return undo;
  }
  #markUndoing(id) {
    const job=this.get(id);
    if (job && job.state!=='undoing') {
      job.state='undoing';
      this.store.saveJob(job);
    }
  }
  #beginUndo(id, run) {
    const drain = run ? run.done.then(()=>{},()=>{}) : Promise.resolve();
    return drain.then(()=>{
      const job=this.get(id);
      const result=this.store.undo(job);
      if (result.conflicts.length) {
        job.state='undo-conflict';
        job.conflicts=result.conflicts;
      } else {
        job.state='undone';
        job.published=0;
        delete job.conflicts;
      }
      this.store.saveJob(job);
      return this.get(id);
    });
  }
  async close() {
    await Promise.all([...this.active.values()].map(r=>r.done));
    await Promise.all([...this.undoing.values()].map(p=>p.catch(()=>{})));
    await this.pool.terminate();
  }
}
module.exports={JobService};
