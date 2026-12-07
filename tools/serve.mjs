import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import ts from '../vendor/typescript/typescript.js';
export const root = path.resolve(fileURLToPath(new URL('..',import.meta.url)));
export async function serve() {
  const compiled = new Map();
  for (const file of fs.readdirSync(path.join(root,'src')).filter(x=>x.endsWith('.ts'))) {
    const result=ts.transpileModule(fs.readFileSync(path.join(root,'src',file),'utf8'),{
      fileName:file, compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ES2022,removeComments:false}});
    const code=result.outputText.replace(/(from\s+["'])(\.\/[^"']+)(["'])/g,(_,a,b,c)=>a+b+(b.endsWith('.js')?'':'.js')+c);
    compiled.set('/src/'+file.replace(/\.ts$/,'.js'),code);
  }
  const server=http.createServer((req,res)=>{
    const url=new URL(req.url,'http://localhost');
    if(compiled.has(url.pathname)){res.setHeader('Content-Type','text/javascript');res.end(compiled.get(url.pathname));return;}
    const rel=url.pathname==='/'?'examples/index.html':decodeURIComponent(url.pathname).slice(1);
    const file=path.resolve(root,rel);
    if(!file.startsWith(root+path.sep)||!fs.existsSync(file)||!fs.statSync(file).isFile()){res.writeHead(404);res.end('missing');return;}
    res.setHeader('Content-Type',file.endsWith('.html')?'text/html':file.endsWith('.css')?'text/css':file.endsWith('.json')?'application/json':'text/javascript');
    res.end(fs.readFileSync(file));
  });
  await new Promise(r=>server.listen(0,'127.0.0.1',r));
  return {server,url:'http://127.0.0.1:'+server.address().port};
}
if(process.argv[1]===fileURLToPath(import.meta.url)) {const {url}=await serve();console.log('Tree demo: '+url);}
