'use strict';
const fs = require('node:fs');
const path = require('node:path');
class Store {
  constructor(file) {
    this.file = file;
    fs.mkdirSync(path.dirname(file), {recursive:true});
    this.state = fs.existsSync(file) ? JSON.parse(fs.readFileSync(file,'utf8')) : {revision:0, documents:{}, jobs:{}};
  }
  snapshot() { return structuredClone(this.state); }
  transaction(change) {
    const next = this.snapshot();
    const result = change(next);
    const temp = this.file + '.pending';
    fs.writeFileSync(temp, JSON.stringify(next));
    fs.renameSync(temp, this.file);
    this.state = next;
    return structuredClone(result);
  }
  saveJob(job) { return this.transaction(s => (s.jobs[job.id] = structuredClone(job))); }
  edit(id, html) {
    return this.transaction(s => (s.documents[id] = {id, html, revision:++s.revision, owner:null}));
  }
  publish(jobId, page) {
    return this.transaction(s => {
      const before = s.documents[page.id] ? structuredClone(s.documents[page.id]) : null;
      const after = {id:page.id, html:page.html, revision:++s.revision, owner:jobId};
      s.documents[page.id] = after;
      return {id:page.id, before, after};
    });
  }
}
module.exports = {Store};
