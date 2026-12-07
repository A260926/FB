import assert from 'node:assert/strict';import crypto from 'node:crypto';import {createSessionUploader} from '../client/uploader.mjs';
export async function run({check,createServer,root}){
  let server,base;const gates=new Map();
  const hooks={beforeChunkPublish:async info=>{const g=gates.get('chunk:'+info.id);if(g){g.enter(info);await g.wait;}},beforeCompletePublish:async info=>{const g=gates.get('complete:'+info.id);if(g){g.enter(info);await g.wait;}}};
  async function start(){server=await createServer({root,hooks});await new Promise(r=>server.listen(0,'127.0.0.1',r));base='http://127.0.0.1:'+server.address().port;}
  const stop=()=>new Promise(r=>server.close(r));
  const gate=(type,id)=>{let enter,release;const entered=new Promise(r=>enter=r),wait=new Promise(r=>release=r);gates.set(type+':'+id,{enter,wait});return {entered,release:()=>{gates.delete(type+':'+id);release();}};};
  async function req(route,{method='GET',key,ticket,json,body}={}){const headers={};if(key)headers['X-Resume-Key']=key;if(ticket){headers.Authorization='Bearer '+ticket.token;headers['X-Upload-Generation']=String(ticket.generation);}if(json)headers['content-type']='application/json';const response=await fetch(base+route,{method,headers,body:json?JSON.stringify(json):body});const text=await response.text();let data;try{data=JSON.parse(text);}catch{}return {status:response.status,data,text};}
  const session=async()=>{const r=await req('/sessions',{method:'POST',json:{name:'fixture.txt',size:8,chunkSize:4}});check(r.status===201,'session create');return r.data;};
  const put=(s,t,n,body)=>req('/sessions/'+s.id+'/chunks?resumableChunkNumber='+n,{method:'POST',ticket:t,body});
  await start();
  try{
    const s=await session();check((await put(s,s.ticket,1,'ABCD')).status===200,'first chunk');
    const request={expectedGeneration:1,requestId:'takeover-fixed'};const r=await req('/sessions/'+s.id+'/takeover',{method:'POST',key:s.resumeKey,json:request});check(r.status===200&&r.data.generation===2,'takeover');
    check((await req('/sessions/'+s.id+'/takeover',{method:'POST',key:s.resumeKey,json:request})).data.token===r.data.token,'ticket replay stable');
    check((await req('/sessions/'+s.id+'/takeover',{method:'POST',key:s.resumeKey,json:{...request,expectedGeneration:2}})).status===409,'request id mismatch');
    check((await put(s,s.ticket,2,'1234')).status===409,'old ticket refused');
    check((await put(s,r.data,1,'ABCD')).status===200,'committed chunk kept');check((await put(s,r.data,1,'WXYZ')).status===409,'different replay refused');
    const g=gate('chunk',s.id);const late=put(s,r.data,2,'1234');await g.entered;
    const next=await req('/sessions/'+s.id+'/takeover',{method:'POST',key:s.resumeKey,json:{expectedGeneration:2,requestId:'takeover-next'}});check(next.status===200,'takeover while body held');g.release();check((await late).status===409,'late body revoked');
    check((await req('/sessions/'+s.id,{key:s.resumeKey})).data.received.join(',')==='1','late chunk not visible');
    check((await put(s,next.data,2,'1234')).status===200,'new generation writes');
    const done=await req('/sessions/'+s.id+'/complete',{method:'POST',ticket:next.data});check(done.status===200&&done.data.sha256===crypto.createHash('sha256').update('ABCD1234').digest('hex'),'object digest');
    check((await req('/sessions/'+s.id,{method:'DELETE',key:s.resumeKey})).status===409,'completed object cannot cancel');await req('/maintenance/collect',{method:'POST'});check((await req('/objects/'+s.id)).text==='ABCD1234','complete survives GC');
    const c=await session();await put(c,c.ticket,1,'ABCD');await put(c,c.ticket,2,'1234');const cg=gate('complete',c.id);const completion=req('/sessions/'+c.id+'/complete',{method:'POST',ticket:c.ticket});await cg.entered;
    check((await req('/sessions/'+c.id,{method:'DELETE',key:c.resumeKey})).status===204,'cancel before publication');cg.release();check((await completion).status===410,'late completion revoked');
    const d=await session();const dg=gate('chunk',d.id);const writing=put(d,d.ticket,1,'ABCD');await dg.entered;check((await req('/sessions/'+d.id,{method:'DELETE',key:d.resumeKey})).status===204,'cancel body');dg.release();check((await writing).status===410,'late chunk after cancellation');
    const race=await session();const contenders=await Promise.all(['a','b'].map(requestId=>req('/sessions/'+race.id+'/takeover',{method:'POST',key:race.resumeKey,json:{expectedGeneration:1,requestId}})));check(contenders.map(x=>x.status).sort().join(',')==='200,409','CAS one winner');
    await stop();await start();check((await req('/sessions/'+s.id,{key:s.resumeKey})).data.state==='complete','complete durable');check((await req('/sessions/'+c.id,{key:c.resumeKey})).data.state==='cancelled','cancel durable');
    await req('/maintenance/collect',{method:'POST'});await req('/maintenance/collect',{method:'POST'});check((await req('/objects/'+c.id)).status===404,'cancel never published');check((await put(d,d.ticket,1,'ABCD')).status===410,'tombstone survives collect');
    const replay=await req('/sessions/'+race.id+'/takeover',{method:'POST',key:race.resumeKey,json:{expectedGeneration:1,requestId:contenders[0].status===200?'a':'b'}});check(replay.status===200&&replay.data.token===contenders.find(x=>x.status===200).data.token,'receipt restart replay');
    const storageMap=new Map();const storage={getItem:k=>storageMap.get(k)??null,setItem:(k,v)=>storageMap.set(k,v),removeItem:k=>storageMap.delete(k)};const instances=[];
    const makeResumable=opts=>{const listeners=new Map();const v={opts,listeners,upload(){v.started=true;},cancel(){v.stopped=true;},abort(){v.stopped=true;},on(k,f){listeners.set(k,f);},addFile(){}};instances.push(v);return v;};
    let drop=true;const takeoverBodies=[];const fetchImpl=async(url,options)=>{const response=await fetch(url,options);if(String(url).endsWith('/takeover')){takeoverBodies.push(options.body);if(drop){drop=false;await response.text();throw Error('response lost');}}return response;};
    const options={base,chunkSize:4,storage,fetchImpl,makeResumable};const file={name:'client.txt',size:8,lastModified:7};let client=createSessionUploader(options);await client.open(file);client.start();check(instances[0].started===true,'production client starts Resumable');let failed=false;try{await client.open(file);}catch{failed=true;}check(failed&&client.snapshot().pendingRequestId!==null,'pending takeover retained');
    client=createSessionUploader(options);await client.open(file);check(takeoverBodies.length===2&&takeoverBodies[0]===takeoverBodies[1],'client replays exact request');check(client.snapshot().generation===2,'client recovered generation');
    const current=instances.at(-1);check(current.opts.forceChunkSize===true&&current.opts.method==='octet'&&current.opts.testChunks===true,'native adapter options');check(typeof current.opts.headers==='function'&&current.opts.headers()['X-Upload-Generation']==='2','fixed instance ticket headers');
    await instances[0].listeners.get('fileSuccess')?.({});check(client.snapshot().state==='active','stale callback ignored');await client.cancel();check(current.stopped===true&&client.snapshot().state==='cancelled','client durable cancellation');
  }finally{for(const g of gates.values())g.enter();await stop();}
}
