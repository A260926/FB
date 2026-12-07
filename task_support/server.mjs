import http from 'node:http';
import {readFile} from 'node:fs/promises';
import {resolve,extname} from 'node:path';
export async function serve(port=0) {
 const root=resolve('.');
 const server=http.createServer(async(req,res)=>{
  try {
   const name=decodeURIComponent(new URL(req.url,'http://localhost').pathname);
   const file=resolve('.'+(name==='/'?'/demo/index.html':name));
   if(!file.startsWith(root+'/'))throw Error('path');
   const type={'.js':'text/javascript','.mjs':'text/javascript','.html':'text/html','.css':'text/css','.json':'application/json'}[extname(file)]??'text/plain';
   res.writeHead(200,{'Content-Type':type,'Cache-Control':'no-store'});res.end(await readFile(file));
  }catch{res.writeHead(404);res.end('not found');}
 });
 await new Promise((ok,bad)=>{server.once('error',bad);server.listen(port,'127.0.0.1',ok);});
 return {server,url:`http://127.0.0.1:${server.address().port}`};
}
