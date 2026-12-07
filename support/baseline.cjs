'use strict';
const assert=require('node:assert/strict');
const native=require('node:http');
const {once}=require('node:events');
const followed=require('../http.js');
const seen=[];
const server=native.createServer((req,res)=>{
  const chunks=[];
  req.on('data',chunk=>chunks.push(chunk));
  req.on('end',()=>{
    const body=Buffer.concat(chunks).toString('hex');
    seen.push({url:req.url,method:req.method,body,headers:req.headers});
    if(req.url.startsWith('/r')) {
      res.writeHead(Number(req.url.slice(2)),{Location:'/echo'});
      res.end('original-redirect-body');
    } else {
      res.setHeader('Content-Type','application/json');
      res.end(JSON.stringify(seen.at(-1)));
    }
  });
});
function request(base,route,options={},body) {
  return new Promise((resolve,reject)=>{
    const req=followed.request(base+route,options,res=>{
      const parts=[];
      res.on('data',p=>parts.push(p));res.on('error',reject);
      res.on('end',()=>resolve({status:res.statusCode,url:res.responseUrl,redirects:res.redirects,data:JSON.parse(Buffer.concat(parts))}));
    });
    req.on('error',reject);
    if(body!==undefined)req.write(body);
    req.end();
  });
}
(async()=>{
  server.listen(0,'127.0.0.1');await once(server,'listening');
  const base='http://127.0.0.1:'+server.address().port;
  const normal=await request(base,'/r302',{trackRedirects:true});
  assert.equal(normal.status,200);assert.equal(normal.data.method,'GET');
  assert.equal(normal.url,base+'/echo');assert.equal(normal.redirects.length,2);
  const payload=Buffer.from([0,65,0xc3,0xa9,255]);
  const replay=await request(base,'/r307',{method:'POST',headers:{'Content-Type':'application/octet-stream'}},payload);
  assert.equal(replay.data.method,'POST');assert.equal(replay.data.body,payload.toString('hex'));
  const rewritten=await request(base,'/r303',{method:'POST',headers:{'Content-Type':'text/plain','Content-Length':'3'}},Buffer.from('abc'));
  assert.equal(rewritten.data.method,'GET');assert.equal(rewritten.data.body,'');
  assert.equal(rewritten.data.headers['content-type'],undefined);
  assert.equal(rewritten.data.headers['content-length'],undefined);
  let hookCalls=0,settled=false,release;
  const gate=new Promise(resolve=>{release=()=>{settled=true;resolve();};});
  const gap=await request(base,'/r302',{method:'GET',beforeRedirect(options,response,request){
    hookCalls++;assert.equal(response.statusCode,302);assert.equal(request.method,'GET');
    options.headers['x-hook']='sync';return gate;
  }});
  assert.equal(hookCalls,1);assert.equal(gap.data.headers['x-hook'],'sync');
  assert.equal(settled,false,'upstream does not await a returned Promise');release();
  console.log('CHECK_BASELINE_OK '+JSON.stringify({requests:seen.length,get:'followed',post307:'byte-exact',post303:'GET without content headers',beforeRedirect:'synchronous; Promise ignored'}));
})().catch(error=>{console.error(error);process.exitCode=1;}).finally(()=>{
  server.close();server.closeAllConnections();
});
