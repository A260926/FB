const http=require('node:http');
const session=require('../index.js');
function deferred(){let resolve;const promise=new Promise(r=>resolve=r);return {promise,resolve};}
const method=(object,name)=>new Promise((resolve,reject)=>object[name](err=>err?reject(err):resolve()));
async function createFixture(options={}){
 const store=options.store||new session.MemoryStore();let generated=0;
 const middleware=session({secret:'local-session-demo-fixture',resave:false,saveUninitialized:false,genid:()=>`demo-sid-${++generated}`,...options,store});
 const gates=new Map();
 const snapshot=req=>({sid:req.sessionID,id:req.session?.id,user:req.session?.user||null,counter:req.session?.counter||0});
 const server=http.createServer((req,res)=>middleware(req,res,err=>{
  if(err){res.statusCode=500;res.end(JSON.stringify({error:err.message,code:err.code}));return;}
  Promise.resolve().then(async()=>{
   const url=new URL(req.url,'http://local');const before=snapshot(req);
   if(url.pathname==='/init'){req.session.user='ada';req.session.counter=1;}
   else if(url.pathname==='/modify'){req.session.counter=(req.session.counter||0)+1;}
   else if(url.pathname==='/save-twice'){req.session.counter=3;await method(req.session,'save');req.session.counter=4;}
   else if(url.pathname==='/reload'){req.session.counter=999;await method(req.session,'reload');}
   else if(url.pathname==='/regenerate'){await method(req.session,'regenerate');req.session.user='grace';}
   else if(url.pathname==='/destroy'){await method(req.session,'destroy');}
   else if(url.pathname==='/hold'){
    const gate=gates.get(url.searchParams.get('gate'));if(!gate)throw Error('Unknown gate');
    gate.entered.resolve(before);await gate.release.promise;
    const count=url.searchParams.get('counter');if(count!==null)req.session.counter=Number(count);
    const action=url.searchParams.get('action');
    if(action==='save'||action==='reload'||action==='destroy')await method(req.session,action);
    if(action==='touch')req.session.touch();
   }
   res.setHeader('Content-Type','application/json');res.end(JSON.stringify({before,...snapshot(req)}));
  }).catch(error=>{if(!res.headersSent)res.statusCode=500;res.end(JSON.stringify({error:error.message,code:error.code}));});
 }));
 await new Promise(r=>server.listen(0,'127.0.0.1',r));
 const port=server.address().port;
 return {store,server,middleware,snapshot,method,
  gate(name){const gate={entered:deferred(),release:deferred()};gates.set(name,gate);return {entered:gate.entered.promise,release:()=>gate.release.resolve()};},
  request(path,cookie){return new Promise((resolve,reject)=>{
   const request=http.get({host:'127.0.0.1',port,path,headers:cookie?{cookie}:{}},res=>{let body='';res.setEncoding('utf8');res.on('data',x=>body+=x);res.on('end',()=>{try{resolve({status:res.statusCode,headers:res.headers,body:JSON.parse(body)});}catch(err){reject(err);}});});request.on('error',reject);
  });},
  close:()=>new Promise(r=>{for(const gate of gates.values())gate.release.resolve();server.close(r);server.closeAllConnections();})
 };
}
function responseCookie(response){return response.headers['set-cookie']?.find(x=>x.startsWith('connect.sid='))?.split(';',1)[0];}
module.exports={createFixture,responseCookie,method,deferred};
