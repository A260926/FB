import fs from 'node:fs';
import path from 'node:path';
import http from 'node:http';
import {fileURLToPath} from 'node:url';
import {stripTypeScriptTypes} from 'node:module';
export const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
export async function serve(port=0){
 const server=http.createServer((req,res)=>{
  try{
   let name=decodeURIComponent(new URL(req.url,'http://localhost').pathname);
   if(name==='/')name='/examples/portal.html';
   let file=path.resolve(root,'.'+name);
   if(!file.startsWith(root+path.sep))throw Error('outside root');
   if(!fs.existsSync(file)&&name.startsWith('/src/')&&name.endsWith('.js'))file=file.slice(0,-3)+'.ts';
   let data=fs.readFileSync(file);
   if(file.endsWith('.ts'))data=stripTypeScriptTypes(data.toString(),{mode:'strip',sourceUrl:name});
   res.setHeader('Content-Type',/\.(m?js|ts)$/.test(file)?'text/javascript':file.endsWith('.html')?'text/html':'text/plain');res.end(data);
  }catch(e){res.writeHead(404);res.end(String(e));}
 });
 await new Promise(r=>server.listen(port,'127.0.0.1',r));
 return {server,url:'http://127.0.0.1:'+server.address().port};
}
if(process.argv[1]===fileURLToPath(import.meta.url)){const {url}=await serve(Number(process.argv[2]||4178));console.log(url);}
