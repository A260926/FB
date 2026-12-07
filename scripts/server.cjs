'use strict';
// Standard-library local host for the unmodified load-balancer example.
// No shared transfer or subscriber protocol is implemented here.
const http=require('node:http'),fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..');
function createServer(){const sessions=new Map();const server=http.createServer(async(req,res)=>{
try {
const u=new URL(req.url,'http://localhost');
if(/^\/load-balancer\/server-loads\/?$/.test(u.pathname)){
const session=u.searchParams.get('session');if(req.method==='PUT'){let body='';for await(const chunk of req){body+=chunk;if(body.length>4096){res.writeHead(413);return res.end();}}const loads=JSON.parse(body);if(!Array.isArray(loads)||loads.length!==3||!loads.every(n=>Number.isFinite(n)&&n>=0&&n<=100)){res.writeHead(400);return res.end('bad loads');}sessions.set(session,loads);res.statusCode=201;}
res.setHeader('Content-Type','application/json');return res.end(JSON.stringify(sessions.get(session)||[50,75,25]));}
const target=path.resolve(root,'.'+(u.pathname.endsWith('/')?u.pathname+'index.html':u.pathname));if(!target.startsWith(root+path.sep)){res.writeHead(403);return res.end();}
const data=fs.readFileSync(target);res.setHeader('Content-Type',target.endsWith('.js')?'text/javascript':target.endsWith('.html')?'text/html':target.endsWith('.jpeg')?'image/jpeg':'text/plain');res.setHeader('Cache-Control','no-store');res.end(data);
}catch(e){res.writeHead(e.code==='ENOENT'?404:400);res.end(e.message);}
});return server;}
module.exports={createServer};
if(require.main===module){const server=createServer();server.listen(Number(process.env.PORT||8080),'127.0.0.1',()=>console.log('LOCAL_LOAD_BALANCER http://127.0.0.1:'+server.address().port+'/load-balancer/'));}
