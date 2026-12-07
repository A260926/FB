'use strict';
// Small fixed-source CommonJS browser adapter, not a webpack replacement.
const fs=require('node:fs');
const path=require('node:path');
const root=path.resolve(__dirname,'..');
function bundle(entry, workerMode=false) {
 const modules=new Map();
 function resolve(from, id) {
  let f=id==='codemirror'?'vendor/codemirror/lib/codemirror.js':
   id.startsWith('codemirror/')?'vendor/'+id:
   path.relative(root,path.resolve(root,path.dirname(from),id));
  if (!path.extname(f)) f+='.js';
  f=f.split(path.sep).join('/');
  if (f.startsWith('../') || !fs.existsSync(path.join(root,f))) throw Error('Unresolved '+from+' -> '+id);
  return f;
 }
 function visit(file) {
  if(modules.has(file)) return;
  modules.set(file,'');
  let text=fs.readFileSync(path.join(root,file),'utf8');
  if(file.endsWith('.css')) {
   text='const el=document.createElement("style");el.textContent='+JSON.stringify(text)+';document.head.appendChild(el);';
  } else {
   text=text.replace(/require\(\s*(['"])([^'"]+)\1\s*\)/g,(all,quote,id)=> {
    const target=resolve(file,id);
    if(target.endsWith('.worker.js')&&!workerMode) {
     const workerScript=bundle(target,true);
     return '({default:class {constructor(){const u=URL.createObjectURL(new Blob(['+JSON.stringify(workerScript)+'],{type:"text/javascript"}));const w=new Worker(u);URL.revokeObjectURL(u);return w;}}})';
    }
    visit(target);return 'require('+JSON.stringify(target)+')';
   });
  }
  modules.set(file,'function(module,exports,require){\n'+text+'\n}');
 }
 visit(entry);
 const defs=[...modules].map(([k,v])=>JSON.stringify(k)+':'+v).join(',\n');
 return '(function(){const modules={'+defs+'};const cache={};function load(id){if(cache[id])return cache[id].exports;const m=cache[id]={exports:{}};modules[id](m,m.exports,load);return m.exports;}return load('+JSON.stringify(entry)+');})();';
}
const out=path.join(root,'task_support/dist');fs.mkdirSync(out,{recursive:true});
const text=bundle('src/mergely.js');fs.writeFileSync(path.join(out,'mergely.js'),text);
fs.copyFileSync(path.join(root,'src/mergely.css'),path.join(out,'mergely.css'));
fs.copyFileSync(path.join(root,'task_support/browser.html'),path.join(out,'index.html'));
console.log('OFFLINE_BUILD_OK bytes='+Buffer.byteLength(text));
