import http from 'node:http';import {readFile}from 'node:fs/promises';import path from 'node:path';
export function server(root){return http.createServer(async(req,res)=>{try{
 const url=new URL(req.url,'http://localhost'),file=path.resolve(root,'.'+(url.pathname==='/'?'/index.html':url.pathname));if(!file.startsWith(root+path.sep))throw Error('path');
 const body=await readFile(file);res.setHeader('Content-Type',({'.js':'text/javascript','.mjs':'text/javascript','.html':'text/html','.json':'application/json'})[path.extname(file)]||'text/plain');res.end(body);
}catch(e){res.statusCode=404;res.end('not found');}});}
