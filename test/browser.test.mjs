import test from 'node:test';
import assert from 'node:assert/strict';
import { access, mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { build } from '../tools/build.mjs';
import { serve } from '../tools/site.mjs';
async function findBrowser() {
 const options=[process.env.CHROME_BIN,'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].filter(Boolean);
 for(const file of options){try{await access(file);return file;}catch{}}
 throw new Error('Chrome/Chromium required. Set CHROME_BIN to the installed executable.');
}
test('unchanged Notyf production modules in real Chrome DOM', {timeout:45000}, async()=>{
 const directory=await mkdtemp(path.join(tmpdir(),'workbench-notyf-'));
 let server;
 let child;
 try {
  const buildDir=path.join(directory,'build');await build(buildDir);
  const site=await serve(buildDir);server=site.server;
  const binary=await findBrowser();console.log(`BROWSER ${binary}`);
  child=spawn(binary,['--headless','--no-sandbox','--disable-gpu','--disable-dev-shm-usage','--no-first-run','--no-default-browser-check','--disable-background-networking',`--user-data-dir=${path.join(directory,'profile')}`,'--dump-dom','--timeout=15000',site.url],{stdio:['ignore','pipe','pipe']});
  let stdout='',stderr='';child.stdout.on('data',d=>stdout+=d);child.stderr.on('data',d=>stderr+=d);
  const timer=setTimeout(()=>child.kill('SIGKILL'),25000);
  const exit=await new Promise((resolve,reject)=>{child.once('error',reject);child.once('close',(code,signal)=>{console.log(`CHROME_EXIT code=${code} signal=${signal} stderr=${stderr.slice(-3000)}`);resolve(code);});});clearTimeout(timer);
  assert.equal(exit,0,stderr.slice(-2500));
  const result=stdout.match(/<pre id="result">([\s\S]*?)<\/pre>/)?.[1];
  assert.ok(result?.startsWith('BASELINE_PASS'),`Browser result: ${result}\n${stderr.slice(-2000)}`);
  console.log(result.replaceAll('&gt;','>').replaceAll('&lt;','<'));
 } finally {if(child && child.exitCode===null)child.kill('SIGKILL');if(server)await new Promise(resolve=>server.close(resolve));await rm(directory,{recursive:true,force:true,maxRetries:4});}
});
