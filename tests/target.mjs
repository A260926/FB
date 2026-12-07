import assert from 'node:assert/strict';
import {createDocumentStores} from '../app/stores.mjs';
import {mountLatestPreview} from '../app/latest-preview.mjs';
import {effectLatest,batch,atom,onMount,cleanStores} from '../vendor/nanostores/index.js';
import {recordRoot,recordResource} from './record-root.mjs';
const deferred=()=>{let resolve,reject;const promise=new Promise((a,b)=>{resolve=a;reject=b});return{promise,resolve,reject}};
const tick=()=>new Promise(resolve=>setTimeout(resolve,0));
const until=async fn=>{const end=Date.now()+3000;while(!fn()){assert(Date.now()<end,'condition timed out');await tick()}};
export async function runTarget() {
  const stores=createDocumentStores('a','light'),root=recordRoot(),calls=[],cleanup=[],errors=[];
  const render=(text,theme,{signal})=>{
    const acquire=deferred(),release=deferred();const call={text,theme,signal,acquire,release};calls.push(call);
    call.resource=recordResource(`${theme}: ${text}`,()=>{cleanup.push(text);return release.promise});
    return acquire.promise;
  };
  const panel=mountLatestPreview(root,stores,{render,report:error=>errors.push(error.message)});
  await until(()=>calls.length===1);
  batch(()=>{stores[0].set('b');stores[1].set('dark')});
  assert(calls[0].signal.aborted,'dependency notification aborts immediately');
  calls[0].acquire.resolve(calls[0].resource);
  await until(()=>cleanup.length===1);
  assert.equal(root.textContent,'','stale acquired resource must not publish');
  assert.equal(calls.length,1,'cleanup blocks replacement');
  stores[0].set('c');await tick();assert.equal(calls.length,1);
  calls[0].release.resolve();
  await until(()=>calls.length===2);
  assert.deepEqual([calls[1].text,calls[1].theme],['c','dark'],'latest dependency vector');
  calls[1].acquire.resolve(calls[1].resource);
  await until(()=>root.textContent==='dark: c');
  const stopped=panel.stop();assert.equal(panel.stop(),stopped,'idempotent stop promise');
  assert.deepEqual(stores.map(s=>s.lc),[0,0],'stop unsubscribes synchronously');
  await until(()=>cleanup.length===2);
  let settled=false;stopped.then(()=>{settled=true});await tick();assert(!settled,'stop waits for resource cleanup');
  stores[0].set('after-stop');calls[1].release.resolve();await stopped;
  assert.equal(calls.length,2,'stop never starts pending work');assert.deepEqual(errors,[]);

  const remount=mountLatestPreview(root,stores,{render:async(text,theme)=>recordResource(`${theme}: ${text}`),report:error=>errors.push(error.message)});
  await until(()=>root.textContent==='dark: after-stop');await remount.stop();
  const gate=deferred(),release=deferred(),events=[],reports=[];
  const h=effectLatest([stores[0]],async(values,ctx)=>{
    ctx.onCleanup(()=>{events.push('first');return release.promise});
    ctx.onCleanup(()=>{events.push('second');throw new Error('cleanup-failed')});
    await gate.promise;throw new Error('run-failed');
  },{onError:(error,detail)=>reports.push([error.message,detail.phase])});
  await tick();const drained=h.stop();gate.resolve();
  await until(()=>events.length===2);
  assert.deepEqual(events,['second','first'],'reverse cleanup after run rejection');
  assert.deepEqual(reports,[['run-failed','run'],['cleanup-failed','cleanup']]);
  release.resolve();await drained;
  const a=atom(0),b=atom(0),vectors=[];
  onMount(b,()=>{a.set(4);b.set(6)});
  const first=effectLatest([a,b],values=>{vectors.push(values)},{onError:error=>{throw error}});
  await tick();assert.deepEqual(vectors,[[4,6]],'onMount updates are included in the first complete vector');
  await first.stop();cleanStores(a,b);
  return {checks:16,summary:'late acquisition released; cleanup serializes runs; latest vector c/dark; stop drains; remount isolated; errors reported; onMount initial vector=4/6'};
}
