const http=require('node:http');
const fs=require('node:fs');
const path=require('node:path');
const build=require('./build.cjs');
const root=path.resolve(__dirname,'..');
build().then(()=>{
 const server=http.createServer((req,res)=>{
  const file=req.url==='/bundle.js'?'.demo-build/bundle.js':req.url==='/'?'demo/index.html':null;
  if(!file){res.writeHead(404);res.end();return;}
  res.setHeader('Content-Type',file.endsWith('.js')?'text/javascript':'text/html; charset=utf-8');
  fs.createReadStream(path.join(root,file)).pipe(res);
 });
 server.listen(4309,'127.0.0.1',()=>console.log('Open http://127.0.0.1:4309/'));
}).catch(e=>{console.error(e);process.exitCode=1;});
