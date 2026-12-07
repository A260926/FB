'use strict';
const test=require('node:test'),assert=require('node:assert/strict'),http=require('node:http');
const proxyLib=require('../');
const listen=s=>new Promise((resolve,reject)=>{s.once('error',reject);s.listen(0,'127.0.0.1',()=>resolve(s.address().port));});
const close=s=>new Promise(resolve=>{s.close(resolve);s.closeAllConnections?.();});
function exchange(port,trailers){return new Promise((resolve,reject)=>{
 const req=http.request({host:'127.0.0.1',port,path:trailers?'/tails':'/plain',method:'POST',agent:false,headers:trailers?{'Transfer-Encoding':'chunked',Trailer:'X-Upload-Sum'}:{}},res=>{
  let text='';res.setEncoding('utf8');res.on('data',x=>text+=x);res.once('error',reject);res.on('end',()=>resolve({body:text,status:res.statusCode,headers:res.headers,rawTrailers:res.rawTrailers}));
 });req.on('error',reject);req.write('alpha');req.write('beta');if(trailers)req.addTrailers({'X-Upload-Sum':'sum-9'});req.end();
});}
test('real production proxy.web forwards normal bodies and exposes present trailer gap',{timeout:15000},async()=>{
 const observed=[];const upstream=http.createServer((req,res)=>{
  let body='';req.setEncoding('utf8');req.on('data',x=>body+=x);req.on('end',()=>{
   observed.push({body,rawTrailers:req.rawTrailers,headers:req.headers});
   if(req.url==='/tails')res.writeHead(200,{'Content-Type':'text/plain',Trailer:'X-Result-Count'});else res.writeHead(200,{'Content-Type':'text/plain'});
   res.write('echo:');res.write(body);if(req.url==='/tails')res.addTrailers({'X-Result-Count':'2'});res.end();
  });
 });
 const upPort=await listen(upstream);const proxy=proxyLib.createProxyServer({target:'http://127.0.0.1:'+upPort});
 const events=[];for(const name of ['proxyReq','proxyRes','end'])proxy.on(name,()=>events.push(name));
 proxy.on('error',(err,req,res)=>{if(!res.headersSent)res.writeHead(502);res.end(String(err));});
 const frontend=http.createServer((req,res)=>proxy.web(req,res));
 try{const port=await listen(frontend);const normal=await exchange(port,false);
  assert.equal(normal.status,200);assert.equal(normal.body,'echo:alphabeta');assert.deepEqual(normal.rawTrailers,[]);
  assert.equal(observed[0].body,'alphabeta');assert.deepEqual(events,['proxyReq','proxyRes','end']);
  console.log('NORMAL real client -> createProxyServer/web -> upstream -> response PASS');
  const tail=await exchange(port,true);assert.equal(tail.body,'echo:alphabeta');
  assert.equal(observed[1].headers.trailer,'X-Upload-Sum');assert.deepEqual(observed[1].rawTrailers,[]);
  assert.equal(tail.headers.trailer,'X-Result-Count');assert.deepEqual(tail.rawTrailers,[]);
  console.log('OBSERVED request Trailer declaration forwarded; upstream rawTrailers=[]');
  console.log('OBSERVED response Trailer declaration forwarded; client rawTrailers=[]');
  console.log('GAP payload survives but neither direction forwards actual trailing fields');
 }finally{await close(frontend);await close(upstream);proxy.close();}
});
