'use strict';
// Recompile application source against dependencies already shipped in upstream dist.
// No application behavior is added by this build adapter.
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const esbuild=require('../.seed-toolchain/node_modules/esbuild');
const original=fs.readFileSync('dist/bundle.js','utf8');
const needle='return __webpack_require__(0);';
if(original.split(needle).length!==2)throw new Error('Unexpected upstream webpack bootstrap');
const legacy=original.replace(needle,'return __webpack_require__;').replace(/\/\/# sourceMappingURL=.*$/m,'');
const mapping={};
for(const m of original.matchAll(/\/\* (\d+) \*\/\s*\/\*![\s\S]*?!\*\*\* ([^\n]+) \*\*\*!/g)){
 let name=m[2];
 if(!name.startsWith('../~/')||name.includes('!'))continue;
 name=name.slice(5).replace(/^famous-flex\/src\//,'famous-flex/');
 mapping[name]=+m[1];
 if(name.endsWith('/index.js'))mapping[name.slice(0,-9)]=+m[1];
 if(name.endsWith('.js'))mapping[name.slice(0,-3)]=+m[1];
}
mapping.autolayout=51;
mapping.codemirror=65;
// Reject a changed snapshot before emitting a loader for the wrong module table.
const req=vm.runInNewContext(legacy,{});
fs.mkdirSync('vendor',{recursive:true});
if(!fs.existsSync('vendor/autolayout.kiwi.cjs')){
 const factory=req.m[51].toString();
 fs.writeFileSync('vendor/autolayout.kiwi.cjs','// Unmodified module 51 from fixed upstream dist/bundle.js. See tools/SOURCE_MANIFEST.json.\n'+factory.slice(factory.indexOf('{')+1,factory.lastIndexOf('}')));
}
if(typeof req(51).VisualFormat.parse!=='function')throw new Error('Missing bundled AutoLayout');
const banner='var __legacyRequire='+legacy+';\nvar __legacyIds='+JSON.stringify(mapping)+';\nfunction require(name){if(!(name in __legacyIds))throw new Error("Unknown bundled dependency "+name);return __legacyRequire(__legacyIds[name]);}\n';
esbuild.build({entryPoints:['src/main.js'],bundle:true,platform:'browser',format:'iife',outfile:'dist/editor.js',banner:{js:banner},plugins:[{
 name:'fixed-upstream-dependencies',setup(build){
  build.onResolve({filter:/.*/},args=>{
   if(args.path==='autolayout')return {path:path.resolve('vendor/autolayout.kiwi.cjs')};
   if(!args.path.startsWith('.')&&!path.isAbsolute(args.path)){
    if(!(args.path in mapping))throw new Error('Not in upstream bundle: '+args.path);
    return {path:args.path,external:true};
   }
  });
  build.onLoad({filter:/\.css$/},args=>({contents:'var style=document.createElement("style");style.textContent='+JSON.stringify(fs.readFileSync(args.path,'utf8'))+';document.head.appendChild(style);',loader:'js'}));
  build.onLoad({filter:/\.html$/},()=>({contents:'module.exports={};',loader:'js'}));
 }
}]}).then(()=>{
 fs.writeFileSync('dist/editor.html',fs.readFileSync('src/index.html','utf8').replace('bundle.js','editor.js'));
 console.log('EDITOR_SOURCE_BUILD_OK');
}).catch(e=>{console.error(e);process.exitCode=1;});
