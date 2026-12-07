import {createApp} from '../src/main.js';import {checks} from './check.js';
const c=checks('transactions');let app;
async function fresh(){app?.dispose();app=await createApp(document.querySelector('#fixture'));return app.editor;}
function throws(fn,part){let error;try{fn();}catch(e){error=e;}c.ok(error&&String(error).includes(part),'expected '+part);}
await c.test('production action is one history, publish and identity unit',async()=>{
 const e=await fresh(),scene=e.scenes.get('s1'),shot=e.shots.items[0],list=e.scenes.items;let count=0;
 e.subscribe(()=>{count++;e.validate();});app.root.querySelector('[data-scene]').value='s1';app.root.querySelector('[data-move]').click();
 c.equal(e.scenes.items.map(s=>s.id),['s2','s3','s1']);c.equal(e.selection.id,'s1');c.equal(e.history.getCommands().length,1);c.equal(count,1);
 e.undo();c.equal(count,2);c.equal(e.scenes.items.map(s=>s.id),['s1','s2','s3']);c.equal(e.selection.id,'s2');
 e.redo();c.equal(count,3);c.ok(e.scenes.get('s1')===scene&&e.shots.items[0]===shot&&e.scenes.items===list);
});
await c.test('nested failure is a local savepoint, outer success publishes once',async()=>{
 const e=await fresh();let count=0;e.subscribe(()=>count++);
 e.transact('outer',()=>{
  e.scenes.move('s3',0);
  try{e.transact('inner',()=>{e.shots.retarget('s1','s2');e.selection.set('s1');throw Error('inner-stop');});}catch(x){c.ok(x.message==='inner-stop');}
  c.equal(e.shots.items.filter(q=>q.scene==='s1').length,2);c.equal(e.selection.id,'s2');e.selection.set('s3');
 });
 c.equal(count,1);c.equal(e.history.getCommands().length,1);c.equal(e.scenes.items.map(s=>s.id),['s3','s1','s2']);
 e.undo();c.equal(e.scenes.items.map(s=>s.id),['s1','s2','s3']);c.equal(e.selection.id,'s2');
});
await c.test('failure preserves redo branch and notification count',async()=>{
 const e=await fresh();e.moveScene('s1',2);e.undo();const before=e.snapshot();let count=0;e.subscribe(()=>count++);
 e.policy.rejectNext('selection.set','redo');throws(()=>e.moveScene('s3',0),'CommandBlocked');c.equal(e.snapshot(),before);c.equal(count,0);
 e.redo();c.equal(e.scenes.items.map(s=>s.id),['s2','s3','s1']);c.equal(e.selection.id,'s1');c.equal(count,1);
 const valid=e.snapshot();count=0;throws(()=>e.transact('dangling',()=>e.scenes.remove('s1')),'InvalidStoryboard');c.equal(e.snapshot(),valid);c.equal(count,0);
});
await c.test('undo and redo failures compensate completed directions before retry',async()=>{
 const e=await fresh();e.moveScene('s1',2);let count=0;e.subscribe(()=>count++);const after=e.snapshot();
 e.policy.rejectNext('scene.move','undo');throws(()=>e.undo(),'CommandBlocked');c.equal(e.snapshot(),after);c.equal(count,0);
 e.undo();const undone=e.snapshot();c.equal(count,1);count=0;
 e.policy.rejectNext('selection.set','redo');throws(()=>e.redo(),'CommandBlocked');c.equal(e.snapshot(),undone);c.equal(count,0);
 e.redo();c.equal(e.snapshot(),after);c.equal(count,1);
});
await c.test('component deletion preserves identities and observer reentry is refused',async()=>{
 const e=await fresh(),scene=e.scenes.get('s1'),shots=[...e.shots.items];let reentry=0;
 const unsub=e.subscribe(()=>{e.validate();throws(()=>e.moveScene('s2',0),'ReentrantEdit');throws(()=>e.undo(),'ReentrantEdit');reentry++;});
 e.removeScene('s1','s2');c.ok(e.shots.items.every(q=>q.scene!=='s1'));c.equal(reentry,1);
 e.undo();c.ok(e.scenes.get('s1')===scene);c.ok(e.shots.items.every((q,i)=>q===shots[i]));c.equal(reentry,2);unsub();
});
await c.test('contributor cases and visual replay are consumed',async()=>{
 await fresh();const tests=await import('./transactions.browser.js');c.ok(typeof tests.run==='function');
 const previous={tests:c.report.tests,assertions:c.report.assertions};await tests.run(c,app);c.ok(c.report.tests>previous.tests);c.ok(c.report.assertions>previous.assertions+1);
 await fresh();const demo=await import('../examples/transaction-replay.js');const events=await demo.run(app);c.ok(Array.isArray(events)&&events.length>0);
 app.root.append(Object.assign(document.createElement('pre'),{textContent:JSON.stringify(events)}));
});
app?.dispose();await c.finish();
