const fs=require('node:fs'),path=require('node:path'),http=require('node:http'),cp=require('node:child_process'),os=require('node:os');
const root=path.resolve(__dirname,'..'),mode=process.argv[2];
if(!['baseline','target','serve'].includes(mode))throw Error('use baseline|target|serve');
const spec=JSON.parse(fs.readFileSync(path.join(__dirname,'spec.json')));

fs.rmSync(path.join(root,'dist'),{recursive:true,force:true});
cp.execFileSync(process.execPath,[path.join(__dirname,'build.cjs')],{stdio:'inherit'});
fs.mkdirSync(path.join(root,'output'),{recursive:true});const output=path.join(root,'output',mode+'.json');fs.rmSync(output,{force:true});
if(mode==='target')for(const file of spec.requiredFiles){const p=path.join(root,file);if(!fs.statSync(p).isFile()||!fs.readFileSync(p,'utf8').trim())throw Error('Missing or empty '+file);}
let browser,profile,timer,done=false;const errors=[];
function finish(error,result){if(done)return;done=true;clearTimeout(timer);if(browser)browser.kill('SIGKILL');server.close();
if(profile)fs.rmSync(profile,{recursive:true,force:true,maxRetries:5,retryDelay:50});
if(error){console.error(error);if(errors.length)console.error(errors.join('').slice(-3000));process.exitCode=1;}else {fs.writeFileSync(output,JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));}}
const server=http.createServer((req,res)=>{
if(req.url==='/__result'&&req.method==='POST'){let body='';req.on('data',x=>{body+=x;if(body.length>100000)req.destroy();});req.on('end',()=>{res.end('ok');try{const r=JSON.parse(body);if(r.mode!==mode||r.error)throw Error(r.error||'wrong mode');for(const g of (mode==='baseline'?spec.baselineGroups:spec.targetGroups))if(!(r.counts[g]>=2))throw Error('Zero/skipped/insufficient assertions: '+g);if(r.checks<2)throw Error('No checks');finish(null,r);}catch(e){finish(e.stack);}});return;}
const relative=decodeURIComponent(new URL(req.url,'http://localhost').pathname).replace(/^\//,'')||'demo.html';const p=path.resolve(root,relative);
if(!p.startsWith(root+path.sep)||!fs.existsSync(p)||!fs.statSync(p).isFile()){res.statusCode=404;res.end('missing');return;}
res.setHeader('Content-Type',p.endsWith('.js')?'text/javascript':p.endsWith('.html')?'text/html':p.endsWith('.json')?'application/json':'text/plain');res.end(fs.readFileSync(p));});
server.listen(0,'127.0.0.1',()=>{const url='http://127.0.0.1:'+server.address().port+(mode==='serve'?'/demo.html':'/task_support/harness.html?mode='+mode);if(mode==='serve'){console.log(url);return;}
profile=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-browser-'));const chrome=process.env.CHROME_BIN||'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
browser=cp.spawn(chrome,['--headless=new','--no-sandbox','--disable-gpu','--disable-background-networking','--no-first-run','--no-default-browser-check','--disable-dev-shm-usage','--user-data-dir='+profile,url],{stdio:['ignore','ignore','pipe']});
browser.stderr.on('data',x=>errors.push(String(x)));browser.on('error',e=>finish(e.message));browser.on('exit',code=>{if(!done)finish('Browser exited before result: '+code);});timer=setTimeout(()=>finish('Browser result timed out'),25000);});
