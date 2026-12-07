'use strict';
const assert=require('node:assert/strict');const {pathToFileURL}=require('node:url');const path=require('node:path');const {runtime}=require('../fixtures/runtime.cjs');
exports.run=async function run() {
  const {createLiveFeed}=await import(pathToFileURL(path.resolve(__dirname,'../app/live-feed.mjs')));
  const r=runtime(),messages=[];
  const feed=createLiveFeed({url:'/events',render:m=>messages.push(m),EventSource:r.EventSource,options:{Transport:r.Transport,headers:{'X-Release':'blue'},withCredentials:true}});
  assert.equal(r.connections.length,1);r.open();r.send('id: 7\r\ndata: build');r.send(' ready\r\n\r\n');
  assert.deepEqual(messages,[{id:'7',text:'build ready'}]);
  r.finish();assert.equal(feed.source.readyState,0);r.clock.advance(999);assert.equal(r.connections.length,1);r.clock.advance(1);assert.equal(r.connections.length,2);
  assert.equal(r.connections[1].url,'/events?lastEventId=7');assert.equal(r.connections[1].credentials,true);assert.equal(r.connections[1].headers['X-Release'],'blue');
  r.open();r.send('id: 8\ndata: complete\n\n');assert.deepEqual(messages.at(-1),{id:'8',text:'complete'});feed.destroy();assert.equal(feed.source.readyState,2);assert.equal(r.clock.pending(),0);
  console.log('BASELINE events='+messages.length+' connections='+r.connections.length+' retry=1000 cursor=7 closed=true timers='+r.clock.pending());
};
if(require.main===module)exports.run().catch(e=>{console.error(e);process.exitCode=1;});
