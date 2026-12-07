import http from 'node:http';
import {readFileSync,existsSync,statSync} from 'node:fs';
import {resolve,extname,relative} from 'node:path';
import {createRequire} from 'node:module';
import {fileURLToPath} from 'node:url';
const root=resolve(fileURLToPath(new URL('..',import.meta.url)));
const require=createRequire(import.meta.url),ts=require('../vendor/typescript-5.8.3/typescript.cjs');
const fixture=JSON.parse(readFileSync(resolve(root,'fixtures/pages.json'),'utf8'));
const aliases={'is-promise':'/vendor/is-promise-4.0.0/index.mjs','path-to-regexp':'/vendor/path-to-regexp-6.2.2/index.mjs'};
const im=`<script type="importmap">${JSON.stringify({imports:aliases})}</script>`;
export const html=k=>`<!doctype html><title>${fixture[k].title}</title><body><main data-barba="wrapper"><section data-barba="container" data-barba-namespace="${k}"><h1>${fixture[k].text}</h1><input value="${k}"><a href="/a">A</a> <a href="/b">B</a> <a href="/c">C</a></section></main>`;
export async function serve(){
 const server=http.createServer((req,res)=>{try{
  let path=decodeURIComponent(new URL(req.url,'http://localhost').pathname);
  if(process.env.TRACE_SERVER)res.on('finish',()=>console.log('HTTP',res.statusCode,path));
  if(/^\/[abc]$/.test(path)){res.setHeader('Content-Type','text/html');res.end(html(path[1]));return;}
  if(path==='/'){res.setHeader('Content-Type','text/html');res.end(readFileSync(resolve(root,'demo/index.html'),'utf8').replace('<!--imports-->',im));return;}
  if(path==='/support/harness.html'){res.setHeader('Content-Type','text/html');res.end(`<!doctype html>${im}<body><pre id="result">PENDING</pre><script type="module" src="/support/harness.mjs"></script>`);return;}
  let file=resolve(root,'.'+path);if(!file.startsWith(root+'/'))throw Error('invalid path');
  if(!existsSync(file)||statSync(file).isDirectory()){for(const suffix of ['.ts','.js','/index.ts'])if(existsSync(file+suffix)){file+=suffix;break;}}
  if(!existsSync(file)||!statSync(file).isFile()){res.writeHead(404);res.end('missing '+path);return;}
  if(file!==resolve(root,'.'+path)){res.writeHead(302,{Location:'/'+relative(root,file)});res.end();return;}
  let code=readFileSync(file);let mime='text/javascript';
  if(file.endsWith('.ts'))code=ts.transpileModule(code.toString(),{compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ES2022}}).outputText;
  else if(file===resolve(root,'package.json')){let pkg=JSON.parse(code);code=`export const version=${JSON.stringify(pkg.version)};export default ${JSON.stringify(pkg)};`;}
  else if(extname(file)==='.json')mime='application/json';else if(extname(file)==='.html')mime='text/html';else if(extname(file)==='.css')mime='text/css';
  res.setHeader('Content-Type',mime);res.end(code);
 }catch(e){res.writeHead(500);res.end(e.stack)}});
 await new Promise((ok,no)=>{server.once('error',no);server.listen(0,'127.0.0.1',ok)});
 return {server,origin:`http://127.0.0.1:${server.address().port}`};
}
if(process.argv[1]===fileURLToPath(import.meta.url)){const {origin}=await serve();console.log('Open '+origin);}
