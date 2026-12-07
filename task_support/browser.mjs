import {spawnSync} from 'node:child_process';
import {existsSync,writeFileSync,mkdirSync,rmSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import path from 'node:path';
const mode=process.argv[2]||'target';
if(!['baseline','target'].includes(mode))throw Error('mode must be baseline or target');
const modules=mode==='baseline'?['task_support/baseline.mjs']:['test/documents.browser.mjs','demo/documents.mjs'];
for(const file of modules)if(!existsSync(file))throw Error('Required module missing: '+file);
if(mode==='target'&&!existsSync('demo/documents.html'))throw Error('Required demo missing: demo/documents.html');
const build=spawnSync(process.execPath,['task_support/build.mjs'],{encoding:'utf8'});
if(build.status!==0)throw Error(build.stderr);process.stdout.write(build.stdout);
const chrome=process.env.CHROME_BIN||'chromium';
mkdirSync('.task-build',{recursive:true});
const html=path.resolve('.task-build/browser.html');
const imports=modules.map((file,i)=>`import * as m${i} from ${JSON.stringify(pathToFileURL(path.resolve(file)).href)};`).join('\n');
writeFileSync(html,`<!doctype html><meta charset="utf-8"><body><pre id="result">PENDING</pre><script>window.process={env:{NODE_ENV:'production',INFERNO_VERSION:'fixed-source'}};</script><script type="module">
${imports}
let count=0;const names=[];
const assert={ok(v,m='ok'){count++;if(!v)throw Error(m)},equal(a,b,m='equal'){count++;if(!Object.is(a,b))throw Error(m+': '+String(a)+' !== '+String(b))},deepEqual(a,b,m='deepEqual'){count++;if(JSON.stringify(a)!==JSON.stringify(b))throw Error(m+': '+JSON.stringify(a)+' !== '+JSON.stringify(b))}};
try {
  const entries=[${modules.map((_,i)=>'m'+i).join(',')}];
  for(let i=0;i<entries.length;i++) {
    const mod=entries[i];if(typeof mod.run!=='function')throw Error('Module must export run(assert)');
    const before=count;const result=await mod.run(assert);if(count<=before)throw Error('Module executed no assertions');
    if(i===0&&${JSON.stringify(mode)}==='target')for(const group of ['documents','migration','reentrant','cleanup'])if(!result?.includes(group))throw Error('Missing scenario '+group);
    names.push(result);
  }
  document.querySelector('#result').textContent=JSON.stringify({status:'PASS',count,names});
}catch(e){document.querySelector('#result').textContent=JSON.stringify({status:'FAIL',message:e.stack||String(e)});}
</script>`);
try {
  const child=spawnSync(chrome,['--headless','--no-sandbox','--single-process','--no-zygote','--disable-gpu','--disable-background-networking','--no-first-run','--allow-file-access-from-files','--dump-dom','--timeout=12000',pathToFileURL(html).href],{encoding:'utf8',timeout:25000,maxBuffer:8*1024*1024});
  if(child.error||child.status!==0)throw Error(child.error?.message||child.stderr);
  const match=child.stdout.match(/<pre id="result">([^<]*)<\/pre>/);
  if(!match)throw Error('Browser did not return result: '+child.stdout);
  const result=JSON.parse(match[1].replaceAll('&quot;','"').replaceAll('&gt;','>').replaceAll('&lt;','<').replaceAll('&amp;','&'));
  if(result.status!=='PASS')throw Error(JSON.stringify(result));
  console.log('CHECK_'+mode.toUpperCase()+' '+JSON.stringify(result));
} finally { rmSync(html,{force:true}); }
