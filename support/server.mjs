import http from 'node:http';
import {readFileSync,existsSync,statSync} from 'node:fs';
import {resolve,relative,extname} from 'node:path';
import {fileURLToPath} from 'node:url';
const root=resolve(fileURLToPath(new URL('..',import.meta.url)));
export async function serve(){
 const server=http.createServer((req,res)=>{try{
  const path=decodeURIComponent(new URL(req.url,'http://localhost').pathname);
  if(path==='/support/harness.html'){res.setHeader('Content-Type','text/html');res.end('<!doctype html><link rel="stylesheet" href="/dist/driver.min.css"><body><pre id="result">PENDING</pre><script type="module" src="/support/harness.mjs"></script>');return;}
  let file=resolve(root,'.'+(path==='/'?'/demo/index.html':path));
  if(!file.startsWith(root+'/'))throw Error('invalid path');
  if(!existsSync(file)||statSync(file).isDirectory()){for(const suffix of ['.js','/index.js'])if(existsSync(file+suffix)){file+=suffix;break;}}
  if(!existsSync(file)||!statSync(file).isFile()){res.writeHead(404);res.end('missing '+path);return;}
  if(file!==resolve(root,'.'+path)&&path!=='/'){res.writeHead(302,{Location:'/'+relative(root,file)});res.end();return;}
  res.setHeader('Content-Type',({'.html':'text/html','.json':'application/json','.css':'text/css'})[extname(file)]||'text/javascript');res.end(readFileSync(file));
 }catch(e){res.writeHead(500);res.end(e.stack)}});
 await new Promise((ok,no)=>{server.once('error',no);server.listen(0,'127.0.0.1',ok)});return {server,origin:`http://127.0.0.1:${server.address().port}`};
}
if(process.argv[1]===fileURLToPath(import.meta.url)){const {origin}=await serve();console.log('Open '+origin);}
