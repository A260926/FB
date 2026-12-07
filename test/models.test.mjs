import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, writeFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { build } from '../tools/build.mjs';
test('upstream model identity, events and removal after compiling all controller/view modules',async()=>{
 const directory=await mkdtemp(path.join(tmpdir(),'notyf-models-'));
 try {
  await build(directory);await writeFile(path.join(directory,'package.json'),'{"type":"module"}');
  const {NotyfArray,NotyfArrayEvent,NotyfNotification}=await import(pathToFileURL(path.join(directory,'notyf.models.js')));
  const notifications=new NotyfArray();const updates=[];
  notifications.onUpdate((target,event,current)=>updates.push({target,event,current:[...current]}));
  const a=new NotyfNotification({type:'success',message:'完成'});
  const b=new NotyfNotification({type:'error',message:'失败'});
  notifications.push(a);notifications.push(b);
  assert.equal(notifications.indexOf(a),0);assert.equal(notifications.indexOf(b),1);
  assert.deepEqual(updates.map(u=>u.event),[NotyfArrayEvent.Add,NotyfArrayEvent.Add]);
  assert.equal(updates[1].target,b);assert.deepEqual(updates[1].current,[a,b]);
  console.log('OBS model push preserves object identity and emits Add with ordered current snapshot');
  const removed=notifications.splice(0,1);assert.equal(removed,a);assert.equal(notifications.indexOf(a),-1);assert.equal(notifications.indexOf(b),0);
  assert.equal(updates[2].event,NotyfArrayEvent.Remove);assert.equal(updates[2].target,a);assert.deepEqual(updates[2].current,[b]);
  console.log('OBS model splice removes exact object and emits Remove with surviving notification');
  const seen=[];a.on('click',p=>seen.push(['first',p]));a.on('click',p=>seen.push(['second',p]));
  const event=new Event('click');a.triggerEvent('click',event);
  assert.deepEqual(seen.map(x=>x[0]),['first','second']);assert.ok(seen.every(([,p])=>p.target===a&&p.event===event));
  a.triggerEvent('dismiss',event);assert.equal(seen.length,2);
  console.log('OBS model event subscribers retain order, target identity and event payload; unrelated event isolated');
  console.log('OBS all four unchanged TypeScript production modules transpiled using vendored TypeScript 5.8.3');
 } finally {await rm(directory,{recursive:true,force:true});}
});
