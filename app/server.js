'use strict';
const http=require('node:http');
const fs=require('node:fs');
const path=require('node:path');
const {Store}=require('./store');
const {JobService}=require('./jobs');
async function body(req) {
  const chunks=[]; let size=0;
  for await (const c of req) {size+=c.length;if(size>1024*1024)throw new Error('request too large');chunks.push(c);}
  return JSON.parse(Buffer.concat(chunks).toString('utf8')||'{}');
}
function createApplication(stateFile, options={}) {
  const store=new Store(stateFile), jobs=new JobService(store,options);
  const server=http.createServer(async(req,res)=>{
    const send=(code,value)=>{res.writeHead(code,{'content-type':'application/json; charset=utf-8'});res.end(JSON.stringify(value));};
    try {
      const url=new URL(req.url,'http://localhost');
      if(req.method==='GET'&&url.pathname==='/api/jobs')return send(200,jobs.list());
      if(req.method==='POST'&&url.pathname==='/api/jobs')return send(202,jobs.start((await body(req)).chapters));
      let m=url.pathname.match(/^\/api\/jobs\/([^/]+)$/);
      if(req.method==='GET'&&m)return send(jobs.get(m[1])?200:404,jobs.get(m[1]));
      m=url.pathname.match(/^\/api\/jobs\/([^/]+)\/undo$/);
      if(req.method==='POST'&&m){const job=await jobs.undo(m[1]);if(!job)return send(404,{error:'not found'});return send(job.state==='undo-conflict'?409:200,job);}
      m=url.pathname.match(/^\/api\/documents\/([a-z][a-z0-9-]*)$/);
      if(req.method==='PUT'&&m){const data=await body(req);if(typeof data.html!=='string')return send(400,{error:'html required'});return send(200,store.edit(m[1],data.html));}
      if(req.method==='GET'&&url.pathname==='/api/documents')return send(200,Object.values(store.snapshot().documents));
      m=url.pathname.match(/^\/pages\/([a-z][a-z0-9-]*)$/);
      if(req.method==='GET'&&m){const doc=store.snapshot().documents[m[1]];if(!doc)return send(404,{error:'missing page'});res.writeHead(200,{'content-type':'text/html; charset=utf-8'});return res.end(doc.html);}
      if(req.method==='GET'&&['/','/app.js','/style.css'].includes(url.pathname)){
        const name=url.pathname==='/'?'index.html':url.pathname.slice(1);
        res.writeHead(200,{'content-type':name.endsWith('.js')?'text/javascript':name.endsWith('.css')?'text/css':'text/html; charset=utf-8'});
        return res.end(fs.readFileSync(path.join(__dirname,'../public',name)));
      }
      send(404,{error:'not found'});
    }catch(error){send(400,{error:error.message});}
  });
  return {server,store,jobs,async close(){await jobs.close();if(server.listening)await new Promise(r=>server.close(r));}};
}
module.exports={createApplication};
