import http from 'node:http';
import {readFileSync,existsSync,statSync} from 'node:fs';
import {resolve,extname} from 'node:path';
import {createRequire} from 'node:module';
import {fileURLToPath} from 'node:url';
const root=resolve(fileURLToPath(new URL('..',import.meta.url)));
const require=createRequire(import.meta.url),ts=require('../vendor/typescript/typescript.js');
const pages=JSON.parse(readFileSync(resolve(root,'fixtures/pages.json'),'utf8'));
const imports=`<script type="importmap">${JSON.stringify({imports:{'delegate-it':'/vendor/delegate-it-6.0.1/index.js','path-to-regexp':'/vendor/path-to-regexp-6.2.2/index.mjs'}})}</script>`;
const style=`<style>html,body,*{overflow-anchor:none;scroll-behavior:auto}body{margin:0;font:16px system-ui}nav{position:fixed;top:0;background:#fff;z-index:10;padding:8px;border:1px solid #999}#swup{padding-top:100px;width:1800px}#paper{background:linear-gradient(#f9f0cf,#b7dcec);position:relative}section.scroller{overflow:auto;width:360px;height:220px;position:absolute;top:400px;border:4px solid #385;overscroll-behavior:auto}.canvas{background:repeating-linear-gradient(45deg,#ced 0px,#ced 50px,#89a 51px,#89a 100px)}#right{left:480px}#result{position:fixed;right:0;top:0;z-index:50;background:white;font-size:11px;max-width:550px;max-height:90vh;overflow:auto}</style>`;
export const html=k=>{const p=pages[k];return `<!doctype html><title>${p.title}</title>${imports}${style}<nav><a href="/a">A</a> <a href="/b">B</a> <a href="/c">C</a> <button id="grow">Expand content</button> <button id="ready">Layout ready</button> <span id="status"></span></nav><main id="swup"><h1>${p.title}</h1><div id="paper" style="height:${p.height}px"><section id="left" class="scroller" data-swup-scroll-scope="left"><div class="canvas" style="width:1800px;height:1600px">Left ${k}</div></section><section id="right" class="scroller" data-swup-scroll-scope="right"><div class="canvas" style="width:1600px;height:1900px">Right ${k}</div></section></div></main>`};
export async function serve(){const server=http.createServer((req,res)=>{try{const path=decodeURIComponent(new URL(req.url,'http://localhost').pathname);
if(/^\/[abc]$/.test(path)){res.setHeader('Content-Type','text/html');res.end(html(path[1]));return;}
if(path==='/'){res.setHeader('Content-Type','text/html');res.end(html('a')+'<script type="module" src="/demo/app.mjs"></script>');return;}
if(path==='/support/harness.html'){res.setHeader('Content-Type','text/html');res.end(html('a')+'<pre id="result">PENDING</pre><script type="module" src="/support/harness.mjs"></script>');return;}
let file=resolve(root,'.'+path);if(!file.startsWith(root+'/'))throw Error('invalid path');
if(!existsSync(file)&&file.endsWith('.js')&&existsSync(file.slice(0,-3)+'.ts'))file=file.slice(0,-3)+'.ts';
if(!existsSync(file)||!statSync(file).isFile()){res.writeHead(404);res.end('missing '+path);return;}
let code=readFileSync(file),mime='text/javascript';
if(file.endsWith('.ts'))code=ts.transpileModule(code.toString(),{compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ES2022}}).outputText;
else if(file===resolve(root,'package.json')){code='export default '+code.toString()+';';}
else if(extname(file)==='.json')mime='application/json';else if(extname(file)==='.html')mime='text/html';
res.setHeader('Content-Type',mime);res.end(code);
}catch(e){res.writeHead(500);res.end(e.stack)}});await new Promise((r,j)=>{server.once('error',j);server.listen(0,'127.0.0.1',r)});return{server,origin:`http://127.0.0.1:${server.address().port}`};}
if(process.argv[1]===fileURLToPath(import.meta.url)){const {origin}=await serve();console.log('Open '+origin);}
