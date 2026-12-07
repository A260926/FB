import http from 'node:http';
import {once} from 'node:events';
import {Writable} from 'node:stream';
import {setImmediate} from 'node:timers/promises';
import {makeApp} from '../app/server.mjs';
import {writeFromReadableStreamDefaultReader} from '../src/utils.ts';
export async function run({check}) {
 const {server,events,pendingSources}=makeApp();server.listen(0,'127.0.0.1');await once(server,'listening');
 const port=server.address().port,agent=new http.Agent({keepAlive:true,maxSockets:1});let firstSocket;
 const get=(path)=>new Promise((resolve,reject)=>{const req=http.get({host:'127.0.0.1',port,path,agent},res=>{const chunks=[];res.on('data',c=>chunks.push(c));res.on('error',reject);res.on('end',()=>resolve({body:Buffer.concat(chunks),status:res.statusCode,headers:res.headers,socket:req.socket}));});req.on('error',reject);});
 try {
  for(const native of [0,1])for(const [id,text] of [['unicode','你好'],['zero',''],['exact','abcdef'],['blob','你好'],['octets',Buffer.from([0,255,1])]]){
   const res=await get('/case/'+id+'?native='+native+(id==='blob'?'&async=1':''));
   check(res.status===200,'real HTTP status '+id);
   check(res.body.equals(Buffer.from(text)),'exact bytes '+id);
   check(Number(res.headers['content-length'])===Buffer.byteLength(text),'declared bytes '+id);
   firstSocket??=res.socket;check(firstSocket===res.socket,'same keepalive connection');
  }
  await Promise.all(pendingSources);
  check(events.filter(e=>e.event==='source-end').length===2,'both response stream paths reach end');
  check(!events.some(e=>e.event==='cancel'),'normal streams are not cancelled');
 }finally{agent.destroy();server.closeAllConnections();await new Promise(r=>server.close(r));}
 let release,pulls=0;const output=[];
 const writable=new Writable({highWaterMark:1,write(chunk,encoding,callback){output.push(Buffer.from(chunk));release=callback;}});
 const source=new ReadableStream({pull(c){pulls++;if(pulls===1)c.enqueue(new Uint8Array([1,2]));else c.close();}},{highWaterMark:0});
 const reader=source.getReader();const completion=writeFromReadableStreamDefaultReader(reader,writable);
 await setImmediate();check(pulls===1,'real writable backpressure stops next read');
 check(output.length===1&&output[0].equals(Buffer.from([1,2])),'first chunk written');
 release();await completion;await setImmediate();check(pulls===2,'drain resumes reader and observes EOF');
 check(writable.writableFinished,'production writer ends sink');
 // Baseline does not demand the new reader-lock cleanup contract.
 reader.releaseLock();
}
