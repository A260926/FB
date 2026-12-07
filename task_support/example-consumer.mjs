import assert from 'node:assert/strict';
import fs from 'node:fs';
import {ReviewStore} from '../app/review-store.mjs';
import {runExample} from '../examples/review.mjs';

assert.equal(typeof runExample,'function','example must export runExample({createStore})');
const instances=[],events=[];
function createStore(doc) {
  const store=new ReviewStore(doc);instances.push(store);
  for(const name of ['apply','decide']) {
    const production=store[name];
    assert.equal(typeof production,'function',`ReviewStore.${name} must be implemented`);
    store[name]=function(...args) {
      const before=store.snapshot(),result=production.apply(store,args),after=store.snapshot();
      events.push({name,args,before,after,result,store});return result;
    };
  }
  return store;
}
const returned=await runExample({createStore});
assert.equal(instances.length,1,'example must create one observed production store');
assert.equal(returned,instances[0],'example must return that production store');
const decisions=events.filter(e=>e.name==='decide');
assert.equal(decisions.length,2,'example must make two decisions');
const [accept,reject]=decisions;
for(const [event,action] of [[accept,'accept'],[reject,'reject']]) {
  const input=event.args[0];
  assert.equal(input.revision,event.before.revision);
  assert.equal(input.items.length,1);
  assert.equal(input.items[0].action,action);
  assert.equal(event.result.ok,true);
  assert.equal(event.result.snapshot,event.after);
  assert.equal(event.after.revision,event.before.revision+1);
  assert.equal(event.after.changes.changes.length,event.before.changes.changes.length-1);
}
const inserted=accept.before.changes.changes[accept.args[0].items[0].index];
assert.ok(inserted&&inserted.fromA===1&&inserted.toA===1&&inserted.toB>inserted.fromB,'accept a leading insertion');
assert.ok(accept.after.doc.eq(accept.before.doc),'accept preserves working document');
assert.ok(!accept.after.baseDoc.eq(accept.before.baseDoc),'accept advances base');
const deleted=reject.before.changes.changes[reject.args[0].items[0].index];
assert.ok(deleted&&deleted.fromA>1&&deleted.toA>deleted.fromA&&deleted.toB===deleted.fromB,'reject a later deletion');
assert.ok(reject.after.baseDoc.eq(reject.before.baseDoc),'reject preserves base');
assert.ok(!reject.after.doc.eq(reject.before.doc),'reject restores working content');
assert.ok(reject.after.doc.eq(reject.after.baseDoc),'both initial edits have been resolved');
const continued=events.slice(events.indexOf(reject)+1);
assert.ok(continued.length>0&&continued.every(e=>e.name==='apply'),'continue editing after rejection');
const final=returned.snapshot();
assert.ok(!final.doc.eq(reject.after.doc),'continuation must change working document');
assert.ok(final.baseDoc.eq(reject.after.baseDoc),'continuation must preserve base');
assert.equal(final.changes.changes.length,1);
const evidence={accepted:1,rejected:1,pending:final.changes.changes.length,
  events:events.map(e=>({operation:e.name,revision:e.after.revision,base:e.after.baseDoc.toJSON(),doc:e.after.doc.toJSON(),pending:e.after.changes.changes.length}))};
fs.mkdirSync('reports',{recursive:true});fs.writeFileSync('reports/example.json',JSON.stringify(evidence,null,2));
console.log(`accepted=${evidence.accepted} rejected=${evidence.rejected} pending=${evidence.pending}`);
