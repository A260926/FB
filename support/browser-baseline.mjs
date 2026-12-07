import {createServer} from 'node:http'
import {readFile, writeFile, unlink} from 'node:fs/promises'
import {existsSync} from 'node:fs'
import {resolve, extname, sep} from 'node:path'
import {spawn} from 'node:child_process'
const root = process.cwd()
const files = process.argv.slice(2)
if (!files.length || files.some(p => !existsSync(resolve(root,p)))) {
  console.error('Missing requested test file'); process.exit(2)
}
for (const file of files) {
  if (!(await readFile(resolve(root,file),'utf8')).trim()) {
    console.error('Empty requested test file: '+file); process.exit(2)
  }
}
const chrome = process.env.CHROME_BIN || ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].find(existsSync)
if (!chrome) throw new Error('Set CHROME_BIN to a Chromium browser executable')
const page = '.browser-run.html'
const imports = files.map(p => '{const before=runnableCount();await import('+JSON.stringify('/'+p)+');if(runnableCount()<=before)throw new Error('+JSON.stringify('No runnable tests registered by '+p)+')}').join(';')
await writeFile(page, '<!doctype html><html><head><script src="/.browser-tools/node_modules/mocha/mocha.js"></script><script src="/.browser-tools/node_modules/chai/chai.js"></script><script>mocha.setup({ui:"bdd",timeout:4000});window.assert=chai.assert</script><script type="module">await import("/dist/index.js");const runnableCount=()=>{let n=0;mocha.suite.eachTest(t=>{if(!t.isPending())n++});return n};'+imports+';mocha.reporter(function(r){let errors=[];r.on("fail",(t,e)=>errors.push(t.fullTitle()+": "+e.message));r.once("end",()=>{document.documentElement.setAttribute("data-result", "done:"+r.stats.tests+":"+r.stats.failures);document.documentElement.setAttribute("data-errors",JSON.stringify(errors))})});mocha.run()</script></head><body></body></html>')
const server=createServer(async(req,res)=>{try{const pathname=decodeURIComponent(new URL(req.url,'http://localhost').pathname);const file=resolve(root,'.'+pathname);if(!file.startsWith(root+sep))throw Error('path');const data=await readFile(file);res.setHeader('Content-Type',extname(file)==='.js'?'text/javascript':extname(file)==='.css'?'text/css':'text/html');res.end(data)}catch{res.writeHead(404);res.end()}})
await new Promise(r=>server.listen(0,'127.0.0.1',r))
const child=spawn(chrome,['--headless','--no-sandbox','--disable-gpu','--disable-dev-shm-usage','--disable-background-networking','--no-first-run','--no-default-browser-check','--user-data-dir='+resolve('.browser-profile'),'--dump-dom','--virtual-time-budget=15000','http://127.0.0.1:'+server.address().port+'/'+page])
let output='',errors='';child.stdout.on('data',d=>output+=d);child.stderr.on('data',d=>errors+=d)
const timer=setTimeout(()=>child.kill('SIGKILL'),40000)
const exit=await new Promise((r,j)=>{child.once('error',j);child.once('close',(code,signal)=>r({code,signal}))})
clearTimeout(timer);server.close();await unlink(page)
const result=output.match(/data-result="done:(\d+):(\d+)"/)
if(!result || exit.code!==0 || Number(result[1])===0){console.error('BROWSER_RUN_FAILED '+JSON.stringify(exit));console.error(errors);console.error(output);process.exit(1)}
console.log('UPSTREAM_BROWSER_TESTS tests='+result[1]+' failures='+result[2])
if(Number(result[2])){console.error(output);process.exit(1)}
