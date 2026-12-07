'use strict';
const assert=require('node:assert/strict');const path=require('node:path');const {pathToFileURL}=require('node:url');const {runtime}=require('../fixtures/runtime.cjs');
exports.run=async function run() {
 const {createLiveFeed}=await import(pathToFileURL(path.resolve(__dirname,'../app/live-feed.mjs')));
 const r=runtime(),messages=[],target=new EventTarget();const nav={onLine:true};
 const feed=createLiveFeed({url:'/events',render:m=>messages.push(m),EventSource:r.EventSource,options:{Transport:r.Transport},eventTarget:target,navigator:nav});
 r.open();r.send('id: 1\ndata: first\n\n');
 target.dispatchEvent(new Event('pagehide'));assert.equal(r.connections[0].aborts,1,'pagehide must suspend real source');
 nav.onLine=false;target.dispatchEvent(new Event('offline'));target.dispatchEvent(new Event('pageshow'));assert.equal(r.connections.length,1,'offline holds suspension');
 r.send('id: 99\ndata: stale\n\n',r.connections[0]);assert.equal(messages.length,1);
 nav.onLine=true;target.dispatchEvent(new Event('online'));assert.equal(r.connections.length,2);assert.equal(r.connections[1].url,'/events?lastEventId=1');r.open();r.send('id: 2\ndata: second\n\n');feed.destroy();target.dispatchEvent(new Event('online'));assert.equal(r.connections.length,2);assert.equal(r.clock.pending(),0);assert.deepEqual(messages,[{id:'1',text:'first'},{id:'2',text:'second'}]);
 const q=runtime(),es=new q.EventSource('/events',{Transport:q.Transport});q.open();q.finish();q.clock.advance(400);es.suspend('manual');q.clock.advance(10000);es.resume('manual');q.clock.advance(599);assert.equal(q.connections.length,1);q.clock.advance(1);assert.equal(q.connections.length,2);es.close();assert.equal(q.clock.pending(),0);
 const z=runtime(),seen=[],s=new z.EventSource('/events',{Transport:z.Transport});z.open();s.onmessage=e=>{seen.push(e.data);s.suspend('manual');s.resume('manual');};z.send('id: 1\ndata: one\n\nid: 2\ndata: two\n\n');assert.deepEqual(seen,['one']);assert.equal(z.connections.length,2);assert.equal(z.connections[1].url,'/events?lastEventId=1');s.close();
 console.log('CONSUMER page-network=isolated frozen-retry=600 reentrant-chunk=stopped');
};
