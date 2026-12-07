import http from 'node:http';
import fs from 'node:fs';
import {setImmediate} from 'node:timers/promises';
import {getRequestListener} from '../src/listener.ts';
import {GlobalResponse,Response as LightResponse} from '../src/response.ts';
const fixtures=JSON.parse(fs.readFileSync(new URL('../fixtures/responses.json',import.meta.url)));
export function makeApp({enforceContentLength=false}={}) {
 const events=[],pendingSources=[];
 const server=http.createServer(getRequestListener((req)=>{
  const url=new URL(req.url);
  if(url.pathname==='/')return new LightResponse(fs.readFileSync(new URL('./index.html',import.meta.url),'utf8'),{headers:{'content-type':'text/html'}});
  if(url.pathname==='/events')return LightResponse.json(events);
  const item=fixtures.find(x=>url.pathname==='/case/'+x.id);
  if(!item)return new LightResponse('missing',{status:404});
  const C=url.searchParams.get('native')==='1'?GlobalResponse:LightResponse;
  let body=item.body;
  if(item.kind==='blob')body=new Blob([item.body]);
  if(item.kind==='bytes')body=new Uint8Array(item.body);
  if(item.kind==='stream'){
   let i=0,settle;pendingSources.push(new Promise(r=>settle=r));
   body=new ReadableStream({async pull(c){await setImmediate();if(i<item.chunks.length){const text=item.chunks[i++];events.push({id:item.id,event:'chunk',text});c.enqueue(new TextEncoder().encode(text));}else{events.push({id:item.id,event:'source-end'});c.close();settle();}},cancel(reason){events.push({id:item.id,event:'cancel',code:reason?.code||null});settle();}},{highWaterMark:0});
  }
  const response=new C(body,{headers:Object.freeze({'Content-Length':item.length})});
  return url.searchParams.has('async')?Promise.resolve(response):response;
 },{overrideGlobalObjects:false,enforceContentLength,onContentLengthError(error,info){events.push({event:'length-error',code:error.code,...info});}}));
 return {server,events,pendingSources};
}
if(process.argv[1]===new URL(import.meta.url).pathname){const {server}=makeApp({enforceContentLength:true});server.listen(8080,'127.0.0.1',()=>console.log('http://127.0.0.1:8080'));}
