import http from 'node:http';import fs from 'node:fs/promises';import path from 'node:path';import {Profiles} from './profiles.mjs';
export async function createServer(){const profiles=new Profiles();await profiles.loadFixture();
 const server=http.createServer(async(req,res)=>{try{
  const u=new URL(req.url,'http://localhost');let value;
  if(u.pathname==='/api/capture'&&req.method==='POST')value=profiles.summary(await profiles.capture());
  else if(u.pathname==='/api/profiles')value=[...profiles.records.keys()].map(id=>profiles.summary(id));
  else if(u.pathname==='/api/raw')value=profiles.get(u.searchParams.get('id')||'1');
  else if(u.pathname==='/api/analyze'||u.pathname==='/api/export'){
   value=await profiles.analyze(u.searchParams.get('id')||'1',{from:Number(u.searchParams.get('from')||0),to:Number(u.searchParams.get('to')||120),focus:JSON.parse(u.searchParams.get('focus')||'[]')});
   if(u.pathname==='/api/export')res.setHeader('Content-Disposition','attachment; filename="selection.json"');
  }else {const file=u.pathname==='/'?'index.html':u.pathname==='/app.mjs'?'web/app.mjs':null;if(!file){res.writeHead(404);res.end();return;}res.setHeader('Content-Type',file.endsWith('.mjs')?'text/javascript':'text/html');res.end(await fs.readFile(path.resolve(file)));return;}
  res.setHeader('Content-Type','application/json');res.end(JSON.stringify(value));
 }catch(e){res.writeHead(400,{'Content-Type':'application/json'});res.end(JSON.stringify({error:e.message}));}});return {server,profiles};}
if(process.argv[1]&&import.meta.url===new URL('file://'+process.argv[1]).href){const {server}=await createServer();server.listen(8080,'127.0.0.1',()=>console.log('http://127.0.0.1:8080'));}
