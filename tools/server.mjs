import {createServer} from 'node:http';
import {readFile} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';
import path from 'node:path';
const root=path.resolve(fileURLToPath(new URL('../',import.meta.url)));
export function serve(port=0){return new Promise(resolve=>{const server=createServer(async(req,res)=>{try{let name=decodeURIComponent(new URL(req.url,'http://localhost').pathname);if(name==='/')name='/examples/index.html';const file=path.resolve(root,'.'+name);if(!file.startsWith(root+path.sep))throw Error('path');const bytes=await readFile(file);res.setHeader('Content-Type',file.endsWith('.mjs')||file.endsWith('.js')?'text/javascript':file.endsWith('.json')?'application/json':file.endsWith('.css')?'text/css':'text/html; charset=utf-8');res.end(bytes);}catch{res.writeHead(404);res.end('not found');}});server.listen(port,'127.0.0.1',()=>resolve(server));});}
