'use strict';
// Replays pagehide -> offline -> pageshow -> online against the real production
// consumer (app/live-feed.mjs) and the controllable transport from
// fixtures/runtime.cjs, then writes the actually rendered messages and the
// actually opened connection urls as JSON.
// usage: node examples/lifecycle.cjs OUTPUT
const fs=require('node:fs');
const path=require('node:path');
const {pathToFileURL}=require('node:url');
const {runtime}=require('../fixtures/runtime.cjs');

async function main(){
  const output=process.argv[2];
  if(!output){console.error('usage: node examples/lifecycle.cjs OUTPUT');process.exit(1);}
  const {createLiveFeed}=await import(pathToFileURL(path.resolve(__dirname,'../app/live-feed.mjs')));
  const r=runtime();
  const messages=[];
  const eventTarget=new EventTarget();
  const nav={onLine:true};
  const feed=createLiveFeed({url:'/events',render:m=>messages.push(m),EventSource:r.EventSource,options:{Transport:r.Transport},eventTarget,navigator:nav});
  r.open();
  r.send('id: 1\ndata: first\n\n');
  eventTarget.dispatchEvent(new Event('pagehide'));
  nav.onLine=false;
  eventTarget.dispatchEvent(new Event('offline'));
  eventTarget.dispatchEvent(new Event('pageshow'));
  nav.onLine=true;
  eventTarget.dispatchEvent(new Event('online'));
  r.open();
  r.send('id: 2\ndata: second\n\n');
  feed.destroy();
  const urls=r.connections.map(wire=>wire.url);
  fs.mkdirSync(path.dirname(path.resolve(output)),{recursive:true});
  fs.writeFileSync(output,JSON.stringify({messages,urls},null,2)+'\n');
  console.log('EXAMPLE_LIFECYCLE messages='+messages.length+' connections='+urls.length+' urls='+urls.join(','));
}
main().catch(e=>{console.error(e);process.exitCode=1;});
