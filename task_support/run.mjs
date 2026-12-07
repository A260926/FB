import {existsSync} from 'node:fs';
import {spawnSync} from 'node:child_process';
const mode=process.argv[2]==='baseline'?'baseline':'target';
const test=mode==='baseline'?'../test/baseline.browser.mjs':'../test/workbench.browser.mjs';
if(!existsSync(new URL(test,import.meta.url)))throw new Error('Required test file missing: '+test);
if(mode==='target'&&!existsSync(new URL('../demo/resource.html',import.meta.url)))throw new Error('Required demo missing: demo/resource.html');
const chrome=process.env.CHROME_BIN||(process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'chromium');
const page=new URL('./harness.html',import.meta.url);page.searchParams.set('mode',mode);
const r=spawnSync(chrome,['--headless','--no-sandbox','--single-process','--no-zygote','--disable-gpu','--disable-background-networking','--disable-extensions','--no-first-run','--no-default-browser-check','--proxy-server=http://127.0.0.1:9','--proxy-bypass-list=<-loopback>','--host-resolver-rules=MAP * ~NOTFOUND','--allow-file-access-from-files','--timeout=10000','--virtual-time-budget=5000','--dump-dom',page.href],{encoding:'utf8',timeout:20000,maxBuffer:4*1024*1024});
if(r.error)throw r.error;
const b=r.stdout.match(/<pre id="result" data-status="(pass|fail)">([\s\S]*?)<\/pre>/);
if(!b||b[1]!=='pass'||r.status!==0){console.error(r.stdout);console.error(r.stderr);process.exit(1);}
console.log(b[2].replaceAll('&lt;','<').replaceAll('&gt;','>').replaceAll('&amp;','&'));
console.log('BROWSER_ASSERTIONS_PASSED');
