'use strict';
const assert=require('node:assert/strict');const {createServer}=require('../app/server.cjs');const {EventSourcePolyfill}=require('../src/eventsource.js');
exports.run=async function run(){
 const server=createServer();await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));const base='http://127.0.0.1:'+server.address().port;let feed;
 try{
  const page=await fetch(base+'/');assert.equal(page.status,200);assert.match(await page.text(),/app\/page.mjs/);
  for(const file of ['/src/eventsource.js','/app/page.mjs','/app/live-feed.mjs']){const response=await fetch(base+file);assert.equal(response.status,200);assert.ok((await response.text()).length>50);}
  const {createLiveFeed}=await import('../app/live-feed.mjs');
  await new Promise((resolve,reject)=>{
   const timeout=setTimeout(()=>reject(new Error('HTTP SSE timeout')),5000);
   feed=createLiveFeed({url:base+'/events',EventSource:EventSourcePolyfill,render(message){try{assert.deepEqual(message,{id:'1',text:'部署检查已开始'});feed.destroy();clearTimeout(timeout);resolve();}catch(e){clearTimeout(timeout);reject(e);}}});
  });
  console.log('HTTP_BASELINE page=200 assets=3 event-id=1 transport=FetchTransport');
 }finally{if(feed)feed.destroy();server.closeAllConnections();await new Promise(resolve=>server.close(resolve));}
};
if(require.main===module)exports.run().catch(e=>{console.error(e);process.exitCode=1;});
