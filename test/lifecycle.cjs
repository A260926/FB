'use strict';
// Lifecycle scenarios for EventSourcePolyfill#suspend/resume and the page-aware live feed.
// Everything is driven by the manual clock and the controllable Transport from
// fixtures/runtime.cjs: time is advanced explicitly, never guessed with real sleeps.
const path=require('node:path');
const {pathToFileURL}=require('node:url');
const {runtime}=require('../fixtures/runtime.cjs');

// The polyfill runs inside a vm context, so match TypeError by name across realms.
function throwsTypeError(fn){try{fn();}catch(e){return e!=null&&e.name==='TypeError';}return false;}

// Reason bookkeeping: validation, dedupe, interleaving, initial reasons, close permanence.
exports.reasons=async function reasons(t){
  const r=runtime();
  const es=new r.EventSource('/events',{Transport:r.Transport});
  for(const bad of['',0,1,null,true,{},[]]){
    t.check(throwsTypeError(()=>es.suspend(bad)),'suspend('+JSON.stringify(bad)+') must throw TypeError');
    t.check(throwsTypeError(()=>es.resume(bad)),'resume('+JSON.stringify(bad)+') must throw TypeError');
  }
  const events=[];
  es.addEventListener('open',()=>events.push('open'));
  es.addEventListener('message',()=>events.push('message'));
  es.addEventListener('error',()=>events.push('error'));
  r.open();
  r.send('id: 1\ndata: a\n\n');
  t.deepEqual(events,['open','message'],'open and message dispatched while connected');
  es.suspend('page');
  t.equal(es.readyState,0,'suspended readyState is CONNECTING');
  t.equal(r.connections[0].aborts,1,'suspend revokes the physical connection immediately');
  t.equal(r.clock.pending(),0,'suspend revokes the heartbeat timer');
  es.suspend('page');
  es.resume('page');
  t.equal(r.connections.length,2,'same reason recorded once: a single resume releases it');
  t.deepEqual(events,['open','message'],'no open/message/error dispatched while suspending');
  r.open();
  t.deepEqual(events,['open','message','open'],'resumed connection opens normally');
  es.suspend('page');
  es.suspend('offline');
  es.resume('page');
  t.equal(r.connections.length,2,'second reason still holds the suspension');
  t.equal(es.readyState,0,'still CONNECTING while held');
  es.resume('offline');
  t.equal(r.connections.length,3,'all reasons released: reconnect');
  es.resume('ghost');
  t.equal(r.connections.length,3,'resuming an unknown reason has no side effects');
  t.equal(r.clock.pending(),1,'only the heartbeat timer remains');
  es.suspend('page');
  es.close();
  t.equal(es.readyState,2,'close is permanently CLOSED');
  es.resume('page');
  t.equal(es.readyState,2,'resume cannot revive a closed source');
  t.equal(r.connections.length,3,'no connection after close');
  t.equal(r.clock.pending(),0,'no timers after close');

  const r2=runtime();
  for(const bad of[[''],['ok',''],['ok',1],'page',[{}],[null],[true]]){
    t.check(throwsTypeError(()=>new r2.EventSource('/events',{Transport:r2.Transport,suspendReasons:bad})),'suspendReasons '+JSON.stringify(bad)+' must throw TypeError');
  }
  t.equal(r2.connections.length,0,'invalid suspendReasons: no transport opened');
  t.equal(r2.clock.pending(),0,'invalid suspendReasons: no timer created');
  const es2=new r2.EventSource('/events',{Transport:r2.Transport,suspendReasons:['page','offline','page']});
  t.equal(r2.connections.length,0,'initial reasons: no connection opened');
  t.equal(r2.clock.pending(),0,'initial reasons: no timer scheduled');
  t.equal(es2.readyState,0,'initial reasons: readyState CONNECTING');
  es2.resume('page');
  t.equal(r2.connections.length,0,'duplicates merged: offline reason still holds');
  es2.resume('offline');
  t.equal(r2.connections.length,1,'all initial reasons released: connect');
  t.equal(r2.connections[0].url,'/events','first connection carries no cursor');
  es2.close();
};

// Retry timing: default reconnect regression, frozen remaining delay, backoff level
// preserved across suspend, partial frames discarded instead of spliced.
exports.retry=async function retry(t){
  const r=runtime();
  const texts=[],lastIds=[];
  const es=new r.EventSource('/events',{Transport:r.Transport});
  es.addEventListener('message',e=>{texts.push(e.data);lastIds.push(e.lastEventId);});
  r.open();
  r.send('id: 9\ndata: one\n\n');
  r.send('id: 10\ndata: partial');// never terminated by a blank line
  r.finish();
  t.equal(es.readyState,0,'failed connection switches back to CONNECTING');
  r.clock.advance(999);
  t.equal(r.connections.length,1,'default reconnect waits the full 1000ms');
  r.clock.advance(1);
  t.equal(r.connections.length,2,'default auto reconnect still fires at 1000ms');
  t.equal(r.connections[1].url,'/events?lastEventId=9','cursor is the last fully dispatched id; partial id discarded');
  r.open();
  r.send('data: tail\n\n');
  t.deepEqual(texts,['one','tail'],'partial data not spliced into the new stream');
  t.deepEqual(lastIds,['9','9'],'cursor continues from the last dispatched event');

  r.finish();// OPEN -> reconnect scheduled in 1000ms
  r.clock.advance(400);
  es.suspend('offline');
  t.equal(es.readyState,0,'suspended while waiting: readyState CONNECTING');
  t.equal(r.clock.pending(),0,'retry timer revoked while suspended');
  r.clock.advance(10000);
  t.equal(r.connections.length,2,'offline time does not consume the remaining delay');
  es.resume('offline');
  r.clock.advance(599);
  t.equal(r.connections.length,2,'remaining 600ms not elapsed yet');
  r.clock.advance(1);
  t.equal(r.connections.length,3,'reconnect after the remaining 600ms, not a fresh 1000ms');

  r.finish();// CONNECTING failure -> backoff level 2000ms
  r.clock.advance(500);
  es.suspend('page');
  r.clock.advance(5000);
  t.equal(r.connections.length,3,'suspend freezes the backoff wait');
  es.resume('page');
  r.clock.advance(1499);
  t.equal(r.connections.length,3,'frozen remainder of 1500ms not elapsed');
  r.clock.advance(1);
  t.equal(r.connections.length,4,'backoff stayed at the 2000ms level: suspend added no extra level');
  es.close();
  t.equal(r.clock.pending(),0,'no timers left after close');
};

// Reentrancy: same-chunk events must not cross a connection switch, synchronous
// transport callbacks must not schedule retries or leave stray connections/timers.
exports.reentrant=async function reentrant(t){
  const r=runtime();
  const seen=[];
  const es=new r.EventSource('/events',{Transport:r.Transport});
  r.open();
  es.addEventListener('message',e=>{
    seen.push(e.data);
    if(e.data==='one'){es.suspend('manual');es.resume('manual');}
  });
  r.send('id: 1\ndata: one\n\nid: 2\ndata: two\n\n');
  t.deepEqual(seen,['one'],'second event of the same chunk must not cross the connection switch');
  t.equal(r.connections.length,2,'resume inside the handler opened a new connection');
  t.equal(r.connections[0].aborts,1,'old connection revoked');
  t.equal(r.connections[1].url,'/events?lastEventId=1','new connection uses the last fully dispatched id');
  r.send('id: 3\ndata: stale\n\n',r.connections[0]);
  t.deepEqual(seen,['one'],'stale progress from the revoked transport ignored');
  r.finish(new Error('stale finish'),r.connections[0]);
  t.equal(r.connections.length,2,'stale finish must not schedule a retry');
  r.open();
  r.send('id: 2\ndata: two\n\n');
  t.deepEqual(seen,['one','two'],'new connection delivers normally');
  es.close();

  // suspend (without resume) inside a handler holds the rest of the chunk
  const r5=runtime();
  const seen5=[];
  const es5=new r5.EventSource('/events',{Transport:r5.Transport});
  r5.open();
  es5.addEventListener('message',e=>{seen5.push(e.data);if(e.data==='x')es5.suspend('page');});
  r5.send('id: 1\ndata: x\n\nid: 2\ndata: y\n\n');
  t.deepEqual(seen5,['x'],'suspended: rest of the chunk discarded');
  t.equal(r5.connections.length,1,'no new connection while suspended');
  t.equal(r5.connections[0].aborts,1,'connection revoked by suspend inside handler');
  es5.resume('page');
  t.equal(r5.connections.length,2,'resume reconnects');
  t.equal(r5.connections[1].url,'/events?lastEventId=1','cursor kept across the switch');
  r5.open();
  r5.send('id: 2\ndata: y\n\n');
  t.deepEqual(seen5,['x','y'],'event redelivered on the new connection');
  es5.close();

  // close inside a handler keeps its existing same-chunk semantics
  const r4=runtime();
  const seen4=[];
  const es4=new r4.EventSource('/events',{Transport:r4.Transport});
  r4.open();
  es4.addEventListener('message',e=>{seen4.push(e.data);es4.close();});
  r4.send('id: 1\ndata: x\n\nid: 2\ndata: y\n\n');
  t.deepEqual(seen4,['x'],'close inside handler stops same-chunk events');
  t.equal(es4.readyState,2,'closed');
  t.equal(r4.connections.length,1,'no reconnect after close');

  // a finish fired synchronously by abort() must not schedule a retry
  const r2=runtime();
  const es2=new r2.EventSource('/events',{Transport:r2.Transport});
  const errors2=[];
  es2.addEventListener('error',()=>errors2.push('error'));
  r2.open();
  r2.connections[0].finishOnAbort=true;
  es2.suspend('page');
  t.equal(r2.connections[0].aborts,1,'suspend aborted the connection');
  t.equal(r2.clock.pending(),0,'synchronous finish during abort must not schedule a retry');
  t.deepEqual(errors2,[],'no error event dispatched for a suspension');
  t.equal(es2.readyState,0,'suspended readyState CONNECTING');
  es2.resume('page');
  t.equal(r2.connections.length,2,'resume reconnects exactly once');
  r2.clock.advance(1000);
  t.equal(r2.connections.length,2,'no stray retry connection left behind');
  es2.close();

  // a Transport failing synchronously inside open() must not leak connections or timers
  const r3=runtime();
  r3.Transport.onOpen=wire=>{wire.finish(new Error('sync open failure'));};
  const es3=new r3.EventSource('/events',{Transport:r3.Transport});
  t.equal(r3.connections.length,1,'single connection attempt');
  t.equal(es3.readyState,0,'reconnecting after the synchronous failure');
  t.equal(r3.clock.pending(),1,'exactly one retry timer scheduled');
  r3.clock.advance(999);
  t.equal(r3.connections.length,1,'retry timer not fired early');
  r3.clock.advance(1);
  t.equal(r3.connections.length,2,'retry fired exactly once');
  r3.Transport.onOpen=null;
  es3.close();
  t.equal(r3.clock.pending(),0,'no timers left after close');

  // suspend+resume inside the open event of a synchronously-opened connection:
  // the replaced connection must be revoked, the new one kept, no timers revived
  const r6=runtime();
  const es6=new r6.EventSource('/events',{Transport:r6.Transport});
  let switched=false;
  es6.onopen=()=>{if(switched)return;switched=true;es6.suspend('manual');es6.resume('manual');};
  r6.Transport.onOpen=wire=>{wire.start(200,'OK','text/event-stream',{});};
  es6.suspend('page');
  es6.resume('page');
  t.equal(r6.connections.length,3,'reentrant switch replaced the connection exactly once');
  t.deepEqual(r6.connections.map(w=>w.aborts),[1,1,0],'stale connections revoked, current connection kept');
  t.equal(es6.readyState,1,'final connection is OPEN');
  t.equal(r6.clock.pending(),1,'only the current heartbeat timer survives');
  const seen6=[];
  es6.onmessage=e=>seen6.push(e.data);
  r6.send('id: 1\ndata: hello\n\n');
  t.deepEqual(seen6,['hello'],'current connection delivers after the reentrant switch');
  es6.close();
  t.equal(r6.clock.pending(),0,'no timers left after close');
};

// Page lifecycle through the real production consumer.
exports.page=async function page(t){
  const {createLiveFeed}=await import(pathToFileURL(path.resolve(__dirname,'../app/live-feed.mjs')));
  const r=runtime();
  const messages=[];
  const target=new EventTarget();
  const nav={onLine:true};
  const feed=createLiveFeed({url:'/events',render:m=>messages.push(m),EventSource:r.EventSource,options:{Transport:r.Transport},eventTarget:target,navigator:nav});
  r.open();
  r.send('id: 1\ndata: first\n\n');
  t.deepEqual(messages,[{id:'1',text:'first'}],'message rendered');
  target.dispatchEvent(new Event('visibilitychange'));
  t.equal(r.connections[0].aborts,0,'visibilitychange must not be treated as offline');
  target.dispatchEvent(new Event('pagehide'));
  t.equal(r.connections[0].aborts,1,'pagehide revokes the connection');
  t.equal(feed.source.readyState,0,'page keeps CONNECTING while hidden');
  target.dispatchEvent(new Event('online'));
  t.equal(r.connections.length,1,'online must not wake a page still hidden');
  target.dispatchEvent(new Event('pageshow'));
  t.equal(r.connections.length,2,'pageshow releases only the page reason');
  t.equal(r.connections[1].url,'/events?lastEventId=1','cursor carried into the new connection');
  r.open();
  nav.onLine=false;
  target.dispatchEvent(new Event('offline'));
  t.equal(r.connections[1].aborts,1,'offline revokes the connection');
  target.dispatchEvent(new Event('pagehide'));
  target.dispatchEvent(new Event('pageshow'));
  t.equal(r.connections.length,2,'pageshow must not wake an offline page');
  r.send('id: 99\ndata: stale\n\n',r.connections[1]);
  t.equal(messages.length,1,'stale frame from the revoked connection ignored');
  nav.onLine=true;
  target.dispatchEvent(new Event('online'));
  t.equal(r.connections.length,3,'online releases only the offline reason');
  t.equal(r.connections[2].url,'/events?lastEventId=1','cursor still intact');
  r.open();
  r.send('id: 2\ndata: second\n\n');
  t.deepEqual(messages,[{id:'1',text:'first'},{id:'2',text:'second'}],'progress continues after resume');
  feed.destroy();
  t.equal(feed.source.readyState,2,'destroy closes the source');
  t.equal(r.clock.pending(),0,'no timers after destroy');
  feed.destroy();
  target.dispatchEvent(new Event('pagehide'));
  target.dispatchEvent(new Event('offline'));
  target.dispatchEvent(new Event('pageshow'));
  target.dispatchEvent(new Event('online'));
  t.equal(r.connections.length,3,'page events after destroy have no side effects');
  r.send('id: 3\ndata: late\n\n',r.connections[2]);
  t.deepEqual(messages,[{id:'1',text:'first'},{id:'2',text:'second'}],'render not called after destroy');

  // startup while offline: suspend through the constructor, never send a first request
  const r2=runtime();
  const messages2=[];
  const target2=new EventTarget();
  const nav2={onLine:false};
  const feed2=createLiveFeed({url:'/events',render:m=>messages2.push(m),EventSource:r2.EventSource,options:{Transport:r2.Transport,suspendReasons:['deploy-hold']},eventTarget:target2,navigator:nav2});
  t.equal(r2.connections.length,0,'offline startup must not send a request first');
  t.equal(r2.clock.pending(),0,'offline startup schedules no timers');
  t.equal(feed2.source.readyState,0,'still CONNECTING');
  nav2.onLine=true;
  target2.dispatchEvent(new Event('online'));
  t.equal(r2.connections.length,0,'caller-provided suspendReasons still hold');
  feed2.source.resume('deploy-hold');
  t.equal(r2.connections.length,1,'all reasons released: connect');
  t.equal(r2.connections[0].url,'/events','first connection carries no cursor');
  r2.open();
  r2.send('id: 1\ndata: resumed\n\n');
  t.deepEqual(messages2,[{id:'1',text:'resumed'}],'render works after recovery');
  feed2.destroy();
  t.equal(r2.clock.pending(),0,'no timers after destroy');
};
