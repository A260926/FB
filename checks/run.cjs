'use strict';
const fs=require('node:fs'), path=require('node:path');
const root=path.resolve(__dirname,'..');process.chdir(root);
const mode=process.argv[2]||'baseline';
if(!['baseline','target'].includes(mode))throw Error('unknown mode');
const entry=mode==='target'?'checks/ordered-selection.js':'checks/baseline.js';
if(!fs.existsSync(entry)||!fs.statSync(entry).size)throw Error('missing new check entry: '+entry);
if(mode==='target'&&(!fs.existsSync('examples/ordered-selection.html')||!fs.statSync('examples/ordered-selection.html').size))throw Error('missing HTML example');
(async()=>{
 const {JSDOM}=require('../vendor/node_modules/jsdom');
 const dom=new JSDOM('<!doctype html><html><body><div id="fixture"></div></body></html>',{url:'http://select2.local/',runScripts:'outside-only',pretendToBeVisual:true});
 const window=dom.window;
 try {
  
  window.eval(fs.readFileSync('tests/vendor/jquery-3.7.1.js','utf8'));
  const definitions=new Map(),instances=new Map();let loading='';
  const resolve=(id,from='')=>{if(!id.startsWith('.'))return id;const a=from.split('/');a.pop();for(const s of id.split('/')){if(s==='..')a.pop();else if(s!=='.')a.push(s);}return a.join('/');};
  const load=(id,from='')=>{id=resolve(id,from);if(id==='jquery')return window.jQuery;if(id==='jquery-mousewheel')return window.jQuery;if(instances.has(id))return instances.get(id);const d=definitions.get(id);if(!d)throw Error('missing AMD '+id);const local=(keys,cb)=>Array.isArray(keys)?cb(...keys.map(k=>load(k,id))):load(keys,id);const value=d.factory(...d.deps.map(dep=>dep==='require'?local:load(dep,id)));instances.set(id,value);return value;};
  window.define=(deps,factory)=>{if(typeof deps==='function'){factory=deps;deps=[];}definitions.set(loading,{deps,factory});};window.define.amd={};
  const sources=[];
  function scan(dir){for(const item of fs.readdirSync(dir,{withFileTypes:true})){const f=path.join(dir,item.name);if(item.isDirectory()){if(item.name!=='i18n')scan(f);}else if(item.name.endsWith('.js'))sources.push(f);}}
  scan('src/js/select2');sources.push('src/js/select2/i18n/en.js','src/js/jquery.select2.js');
  for(const f of sources){loading=f.replace('src/js/','').replace(/\.js$/,'');window.eval(fs.readFileSync(f,'utf8'));}
  load('jquery.select2');
  const groups=mode==='target'?['source_order','navigation','reorder','reconcile','reset','compat']:['baseline'];
  const counts=Object.fromEntries(groups.map(g=>[g,0]));
  const h={check(group,condition,label){if(!(group in counts))throw Error('unknown group '+group);if(!condition)throw Error(group+': '+label);counts[group]++;console.log('CHECK '+group+' '+label);},tick:()=>new Promise(r=>setTimeout(r,0))};
  window.eval(fs.readFileSync(entry,'utf8'));
  if(typeof window.runChecks!=='function')throw Error('runChecks(h) required');
  await window.runChecks(h);
  for(const [g,n]of Object.entries(counts))if(n<1)throw Error('empty group '+g);
  console.log((mode==='target'?'SELECT2_ORDERED_OK':'SELECT2_BASELINE_OK')+' checks='+Object.values(counts).reduce((a,b)=>a+b,0)+' '+JSON.stringify(counts));
 if(mode==='target'){const b=require('node:child_process').spawnSync(process.execPath,[__filename,'baseline'],{stdio:'inherit'});if(b.status!==0)throw Error('baseline failed');}
 }finally{window.close();}
})().catch(e=>{console.error(e.stack);process.exitCode=1;});
