import http from 'node:http';import fs from 'node:fs';import path from 'node:path';import {fileURLToPath} from 'node:url';
export const root=path.resolve(fileURLToPath(new URL('..',import.meta.url)));
export async function serve(){
 const version=JSON.parse(fs.readFileSync(path.join(root,'package.json'),'utf8')).version;
 const server=http.createServer((req,res)=>{
  const url=new URL(req.url,'http://localhost');const rel=url.pathname==='/'?'examples/index.html':decodeURIComponent(url.pathname).slice(1);const file=path.resolve(root,rel);
  if(!file.startsWith(root+path.sep)||!fs.existsSync(file)||!fs.statSync(file).isFile()){res.writeHead(404);res.end('missing');return;}
  res.setHeader('Content-Type',file.endsWith('.html')?'text/html':file.endsWith('.json')?'application/json':file.endsWith('.css')?'text/css':'text/javascript');
  let body=fs.readFileSync(file);if(rel==='src/Sortable.js')body=body.toString().replace("import { version } from '../package.json';",'const version = '+JSON.stringify(version)+';');res.end(body);
 });await new Promise(r=>server.listen(0,'127.0.0.1',r));return {server,url:'http://127.0.0.1:'+server.address().port};
}
if(process.argv[1]===fileURLToPath(import.meta.url)){const {url}=await serve();console.log('Sorting demo: '+url);}
