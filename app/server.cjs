'use strict';
const http=require('node:http');const fs=require('node:fs');const path=require('node:path');
exports.createServer=function createServer() {
  return http.createServer((req,res)=>{
    const u=new URL(req.url,'http://localhost');
    if(u.pathname==='/events') {
      res.writeHead(200,{'content-type':'text/event-stream','cache-control':'no-store'});
      const previous=u.searchParams.get('lastEventId')||'';
      const id=previous===''?1:Number(previous)+1;
      res.write('id: '+id+'\ndata: 部署检查已开始\n\n');
      const timer=setInterval(()=>res.write(': heartbeat\n\n'),1000);
      res.on('close',()=>clearInterval(timer));return;
    }
    if(u.pathname==='/') {res.setHeader('content-type','text/html; charset=utf-8');res.end('<meta charset="utf-8"><title>部署进度</title><h1>部署进度</h1><ol id="events"></ol><button id="close">关闭连接</button><script src="/src/eventsource.js"></script><script type="module" src="/app/page.mjs"></script>');return;}
    if(['/src/eventsource.js','/app/page.mjs','/app/live-feed.mjs'].includes(u.pathname)){res.setHeader('content-type','text/javascript');res.end(fs.readFileSync(path.join(__dirname,'..',u.pathname)));return;}
    res.writeHead(404);res.end();
  });
};
if(require.main===module)exports.createServer().listen(8081,'127.0.0.1',()=>console.log('http://127.0.0.1:8081'));
