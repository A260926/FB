import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import {fileURLToPath} from 'node:url';
import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
import test from 'node:test';
const require=createRequire(import.meta.url);
const {JSDOM,VirtualConsole}=require('../vendor/dom/node_modules/jsdom');
const root=fileURLToPath(new URL('../',import.meta.url));
const file=path.resolve(root,process.argv[2]||'support/baseline.js');
assert(file.startsWith(root)&&fs.existsSync(file),'Test file must exist inside source root: '+file);
test(path.basename(file)+' using production source and jsdom 26.1.0', {timeout:30000}, async()=>{
  const temp=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-dom-'));
  const vc=new VirtualConsole();
  const dom=new JSDOM('<!doctype html><html><body></body></html>',{url:'http://fixture.invalid/',runScripts:'outside-only',pretendToBeVisual:true,virtualConsole:vc});
  const w=dom.window;
  let done,fail;
  const finished=new Promise((resolve,reject)=>{done=resolve;fail=reject});
  w.check=(ok,label)=>{assert(ok,label);console.log(label)};
  w.observe=(label,value)=>console.log('OBS '+label+': '+JSON.stringify(value));
  w.done=done;w.fail=fail;
  w.addEventListener('error',e=>fail(e.error||Error(e.message)));
  vc.on('jsdomError',e=>fail(e));
  const execute=p=>w.eval(fs.readFileSync(p,'utf8')+'\n//# sourceURL='+p);
  try {
    for(const p of ['lib/jquery.js','src/jquery-ui-dependencies/jquery.fancytree.ui-deps.js','src/jquery.fancytree.js','src/jquery.fancytree.multi.js'])execute(path.join(root,p));
    execute(file);
    await finished;
    console.log('OBSERVATIONS_COMPLETE');
  } finally {w.close();fs.rmSync(temp,{recursive:true,force:true});}
});
