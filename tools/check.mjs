import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {once} from 'node:events';
import {makeServer} from './serve.mjs';
const mode=process.argv[2]||'baseline';
assert(['baseline','target'].includes(mode));
if(mode==='target') for(const file of ['test/selection-sets.browser.js','examples/selection-sets.js']) assert(fs.existsSync(file),'Required file missing: '+file);
const browser=process.env.CHROME_BIN;if(!browser)throw Error('Set CHROME_BIN to Chrome/Chromium');
const profile=fs.mkdtempSync(path.join(os.tmpdir(),'selection-browser-'));
const server=makeServer();server.listen(0,'127.0.0.1');await once(server,'listening');
const child=spawn(browser,['--headless','--single-process','--no-zygote','--no-sandbox','--disable-gpu','--disable-background-networking','--disable-component-update','--no-first-run','--remote-debugging-port=0','--user-data-dir='+profile,'about:blank']);
let ws,seq=0;const pending=new Map();
try {
 const endpoint=await new Promise((resolve,reject)=>{let text='';const timer=setTimeout(()=>reject(Error('Browser startup timeout')),15000);child.stderr.on('data',c=>{text+=c;const m=text.match(/DevTools listening on (ws:\/\/[^\s]+)/);if(m){clearTimeout(timer);resolve(m[1]);}});child.once('error',reject);});
 ws=new WebSocket(endpoint);await once(ws,'open');
 ws.onmessage=e=>{const m=JSON.parse(e.data);if(m.id){const p=pending.get(m.id);pending.delete(m.id);m.error?p.reject(Error(JSON.stringify(m.error))):p.resolve(m.result);}};
 const call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{const id=++seq;pending.set(id,{resolve,reject});ws.send(JSON.stringify({id,method,params,sessionId}));});
 const {targetId}=await call('Target.createTarget',{url:'about:blank'});
 const {sessionId}=await call('Target.attachToTarget',{targetId,flatten:true});
 const evaluate=async(expression)=>{const r=await call('Runtime.evaluate',{expression,awaitPromise:true,returnByValue:true},sessionId);if(r.exceptionDetails)throw Error(JSON.stringify(r.exceptionDetails));return r.result.value;};
 await call('Page.navigate',{url:`http://127.0.0.1:${server.address().port}/src/`},sessionId);
 for(let i=0;i<200;i++){if(await evaluate("typeof svgCanvas!=='undefined' && !document.body.classList.contains('loading')"))break;if(i===199)throw Error('Editor failed to load');await new Promise(r=>setTimeout(r,25));}
 await evaluate("window.taskAssertions=0;window.taskCheck=(value,message)=>{if(!value)throw Error(message);window.taskAssertions=(window.taskAssertions||0)+1;};");
 await evaluate(fs.readFileSync('test/baseline.browser.js','utf8'));
 const baseline=await evaluate('runBaseline({check:taskCheck})');assert(baseline.count>=8);console.log('BASELINE_DOM_GROUP_HISTORY_COPY',JSON.stringify(baseline));
 if(mode==='target'){
  await evaluate(fs.readFileSync('test/selection-sets.browser.js','utf8'));
  const before=await evaluate('taskAssertions');await evaluate('runSelectionSets({check:taskCheck})');assert(await evaluate('taskAssertions')>before,'No target assertions');
  await evaluate(fs.readFileSync('examples/selection-sets.js','utf8'));const events=await evaluate('demoSelectionSets({check:taskCheck})');assert(Array.isArray(events)&&events.length>0);console.log('SELECTION_SET_TARGET_AND_DEMO',events.length);
 }
} finally {ws?.close();child.kill();server.closeAllConnections();await new Promise(r=>server.close(r));if(child.exitCode===null)await once(child,'exit').catch(()=>{});fs.rmSync(profile,{recursive:true,force:true});}
