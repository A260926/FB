import fs from 'node:fs';import path from 'node:path';import {createRequire} from 'node:module';
const require=createRequire(import.meta.url),ts=require('../.task-deps/node_modules/typescript/lib/typescript.js');
fs.rmSync('.task-build',{recursive:true,force:true});
for(const [name,module] of [['cjs',ts.ModuleKind.CommonJS],['esm',ts.ModuleKind.ES2020]]){
 const out='.task-build/'+name;fs.mkdirSync(out,{recursive:true});fs.writeFileSync(out+'/package.json',JSON.stringify({type:name==='cjs'?'commonjs':'module'}));
 function resolveImport(spec,p,dest){
  if(spec==='fuse.js'||spec==='fuse.js/basic')return './'+path.relative(path.dirname(dest),'.task-deps/node_modules/fuse.js/dist/'+(spec==='fuse.js'?'fuse.mjs':'fuse.basic.mjs')).split(path.sep).join('/');
  if(!spec.startsWith('.'))return spec;
  let file=path.resolve(path.dirname(p),spec);if(fs.existsSync(file)&&fs.statSync(file).isDirectory())return spec+'/index.js';
  return /\.[cm]?js$/.test(spec)?spec:spec+'.js';
 }
 function walk(dir){for(const e of fs.readdirSync(dir,{withFileTypes:true})){
 const p=path.join(dir,e.name);if(e.isDirectory()){walk(p);continue;}if(!p.endsWith('.ts')||p.endsWith('.d.ts'))continue;
 const dest=path.join(out,path.relative('src',p)).replace(/\.ts$/,'.js');fs.mkdirSync(path.dirname(dest),{recursive:true});
 let text=fs.readFileSync(p,'utf8').replaceAll('process.env.CHOICES_CAN_USE_DOM',"'1'").replaceAll('process.env.CHOICES_SEARCH_FUSE',"'full'").replaceAll('process.env.CHOICES_SEARCH_KMP',"'0'");
 const result=ts.transpileModule(text,{fileName:p,reportDiagnostics:true,compilerOptions:{module,target:ts.ScriptTarget.ES5,esModuleInterop:true,downlevelIteration:true}});if(result.diagnostics?.some(d=>d.category===ts.DiagnosticCategory.Error))throw Error('TypeScript syntax error '+p);
 let output=result.outputText;if(name==='esm')output=output.replace(/(from\s+['"])([^'"]+)(['"])/g,(_,a,s,b)=>a+resolveImport(s,p,dest)+b);fs.writeFileSync(dest,output);
 }}walk('src');
}
console.log('BUILD_OK noUiSlider production source');
