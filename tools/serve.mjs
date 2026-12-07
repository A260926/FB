import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
export function makeServer(root=process.cwd()) {
 return http.createServer((req,res)=>{try {
 const file=path.resolve(root,'.'+decodeURIComponent(new URL(req.url,'http://localhost').pathname));
 if(!file.startsWith(root+path.sep)) throw Error('path');
 const name=fs.statSync(file).isDirectory()?path.join(file,'index.html'):file;
 const mime={'.js':'text/javascript','.html':'text/html','.svg':'image/svg+xml','.css':'text/css','.json':'application/json'};
 res.setHeader('Content-Type',mime[path.extname(name)]||'application/octet-stream');fs.createReadStream(name).pipe(res);
 }catch{res.writeHead(404);res.end();}});
}
if(process.argv[1]===new URL(import.meta.url).pathname){const s=makeServer();s.listen(8080,'127.0.0.1',()=>console.log('http://127.0.0.1:8080/src/'));}
