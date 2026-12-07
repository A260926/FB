import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath,pathToFileURL} from 'node:url';
import {createRequire} from 'node:module';
import ts from '../vendor/typescript/typescript.cjs';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const require=createRequire(path.join(root,'vendor/dom/package.json'));
const {JSDOM}=require('jsdom');
const dom=new JSDOM('<!doctype html><body></body>',{url:'https://example.test/form'});
const work=fs.mkdtempSync(path.join(os.tmpdir(),'auto-check-baseline-'));
try {
  for(const key of ['window','document','customElements','HTMLElement','HTMLInputElement','Event','CustomEvent','FormData','DOMException'])
    globalThis[key]=key==='window'?dom.window:dom.window[key];
  globalThis.fetch=(...args)=>dom.window.fetch(...args);
  fs.cpSync(path.join(root,'src'),path.join(work,'src'),{recursive:true});
  fs.cpSync(path.join(root,'vendor/mini-throttle'),path.join(work,'vendor/mini-throttle'),{recursive:true});
  fs.cpSync(path.join(root,'support'),path.join(work,'support'),{recursive:true});
  fs.writeFileSync(path.join(work,'package.json'),'{"type":"module"}');
  for(const f of fs.readdirSync(path.join(work,'src'))) {
    if(!f.endsWith('.ts')||f.endsWith('.d.ts'))continue;
    const src=fs.readFileSync(path.join(work,'src',f),'utf8');
    const code=ts.transpileModule(src,{compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ES2022}}).outputText
      .replaceAll("'@github/mini-throttle'","'../vendor/mini-throttle/index.js'");
    fs.writeFileSync(path.join(work,'src',f.slice(0,-3)+'.js'),code);
  }
  const {default:run}=await import(pathToFileURL(path.join(work,'support/baseline.js')));
  const result=await run();
  if(!JSON.stringify(result).includes('CHECK_BASELINE_OK'))throw Error('Missing baseline observations');
  console.log('PASS '+JSON.stringify({...result,dom:'jsdom 26.1.0'}));
} finally {dom.window.close();fs.rmSync(work,{recursive:true,force:true});}
