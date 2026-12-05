const fs=require('node:fs'),path=require('node:path'),Module=require('node:module');
const ts=require('../vendor/typescript/typescript.js');
// Headless model tests never create DOM elements; this supplies the browser type guard.
globalThis.Element ??= class Element {};
const root=path.resolve(__dirname,'..'),cache=new Map();
function load(file){
 file=path.resolve(file);if(cache.has(file))return cache.get(file).exports;
 const m={exports:{}};cache.set(file,m);
 const requireLocal=name=>{
  if(name.startsWith('node:'))return require(name);
  if(name.startsWith('vis-util/'))return require('../vendor/vis-util/standalone/umd/vis-util.cjs');
  if(name.startsWith('vis-data/'))return load(path.join(root,'vendor/vis-data/esnext/esm/vis-data.mjs'));
  if(name==='uuid')return load(path.join(root,'vendor/uuid/dist/index.js'));
  if(!name.startsWith('.'))throw Error('Dependency unavailable: '+name);
  return load(path.resolve(path.dirname(file),name));
 };
 const output=ts.transpileModule(fs.readFileSync(file,'utf8'),{fileName:'source.ts',compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2020,esModuleInterop:true}}).outputText;
 new Function('require','module','exports',output+'\n//# sourceURL='+file)(requireLocal,m,m.exports);
 return m.exports;
}
module.exports={load:rel=>load(path.join(root,rel))};
