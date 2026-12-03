import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import puppeteer from 'puppeteer';
const files = process.argv.slice(2);
if (!files.length) throw new Error('Pass one or more browser test modules');
for (const file of files) await readFile(file);
const root = process.cwd();
const html = `<!doctype html><meta charset="UTF-8"><script src="/node_modules/mocha/mocha.js"></script><script src="/node_modules/chai/chai.js"></script><script src="/node_modules/sinon/pkg/sinon.js"></script><div id="mocha"></div><div id="container"></div><script>mocha.setup({ui:'bdd',timeout:5000}); window.assert=chai.assert;</script><script type="module">try { ${files.map(f=>`await import(${JSON.stringify('/'+f)});`).join('\n')} const failures=[]; const runner=mocha.run(); runner.on('fail',(test,error)=>failures.push({title:test.fullTitle(),error:error.stack})); runner.on('end',()=>window.__result={...runner.stats,failures}); } catch(error){window.__result={error:error.stack};}</script>`;
const server = http.createServer(async(req,res)=>{
 try {
  const url = new URL(req.url,'http://localhost');
  if(url.pathname==='/__runner'){res.setHeader('content-type','text/html');res.end(html);return;}
  const file=path.resolve(root,'.'+decodeURIComponent(url.pathname));
  if(!file.startsWith(root+path.sep)){res.writeHead(403).end();return;}
  const data=await readFile(file);
  res.setHeader('content-type',file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':'application/octet-stream');res.end(data);
 } catch {res.writeHead(404).end();}
});
await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
let browser;
try {
 browser=await puppeteer.launch({executablePath:process.env.CHROME_BIN || (process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':undefined),headless:true,args:['--no-sandbox'],userDataDir:undefined});
 const page=await browser.newPage();
 await page.setViewport({width:1000,height:800});
 page.on('pageerror',error=>process.stderr.write(error.stack+'\n'));
 await page.goto(`http://127.0.0.1:${server.address().port}/__runner`);
 await page.waitForFunction(()=>window.__result,{timeout:60000});
 const result=await page.evaluate(()=>window.__result);console.log(JSON.stringify(result,null,2));
 if(result.error || result.failures.length || !result.passes) process.exitCode=1;
} finally {await browser?.close();await new Promise(resolve=>server.close(resolve));}
