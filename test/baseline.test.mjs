import test from 'node:test';
import assert from 'node:assert/strict';
import priorityQueue from '../lib/priorityQueue.js';
import auto from '../lib/auto.js';
const turn = () => new Promise(resolve => setImmediate(resolve));
test('stable ready priority and real queue drain', async () => {
  const starts=[];
  const q=priorityQueue((task,cb)=>{starts.push(task); cb(null, task.toUpperCase());},1);
  q.pause();
  const out=[q.pushAsync('low',5),q.pushAsync('first',1),q.pushAsync('second',1)];
  q.resume();
  assert.deepEqual(await Promise.all(out),['LOW','FIRST','SECOND']);
  assert.deepEqual(starts,['first','second','low']);
  assert.equal(q.idle(),true); assert.equal(q.running(),0);
  console.log('BASELINE priority=first,second,low idle=true');
});
test('dependency join receives only completed results', async () => {
  const trace=[];
  let releaseA; const gate=new Promise(r=>releaseA=r);
  const done=auto({a: async()=>{trace.push('a:start'); await gate; trace.push('a:end'); return 2;},
    b: async()=>{trace.push('b:end'); return 3;},
    join:['a','b',async results=>{trace.push('join'); return results.a+results.b;}]},2);
  await turn(); assert.equal(trace.includes('join'),false);
  releaseA(); assert.deepEqual(await done,{a:2,b:3,join:5});
  assert.ok(trace.indexOf('join')>trace.indexOf('a:end'));
  console.log('BASELINE dependency join=5 blocked-before-a=true');
});
test('existing priority queue does not preempt an active worker', async () => {
  const trace=[]; let release;
  const q=priorityQueue((id,cb)=>{trace.push(id); if(id==='active')release=()=>cb(null,id);else cb(null,id);},1);
  const active=q.pushAsync('active',9); await turn();
  const urgent=q.pushAsync('urgent',0); await turn();
  assert.deepEqual(trace,['active']); assert.equal(q.running(),1);
  release(); await Promise.all([active,urgent]); assert.deepEqual(trace,['active','urgent']);
  console.log('BASELINE active-not-preempted=true urgent-started-after-release=true');
});
