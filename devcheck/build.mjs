// Offline source-to-ESM adapter for this pinned upstream tree; not a typechecker.
// Requires Node >=22.15, no npm packages. Does not modify production sources.
// Also lowers the pinned tree's single-line constructor parameter properties.
import {stripTypeScriptTypes} from 'node:module';
import {readFileSync,writeFileSync,readdirSync,mkdirSync} from 'node:fs';
import path from 'node:path';
const sourceDir=path.resolve('src');
const out=path.resolve('.workbench-build/src');
const files=readdirSync(sourceDir).filter(f=>f.endsWith('.ts')&&!f.endsWith('.d.ts'));
function lowerParameters(s){
  return s.replace(/constructor\(([^\n]*)\) \{(\s*super\([^;\n]*\);)?/g,(_m,params,superCall='')=>{
    const fields=[...params.matchAll(/\b(?:public|protected|private)\s+(?:readonly\s+)?(\w+)\s*:/g)].map(m=>m[1]);
    const ordinary=params.replace(/\b(?:public|protected|private|readonly)\s+/g,'');
    return `constructor(${ordinary}) {${superCall}`+fields.map(n=>`\n    this.${n} = ${n};`).join('');
  });
}
const texts=new Map(files.map(f=>[f,stripTypeScriptTypes(lowerParameters(readFileSync(path.join(sourceDir,f),'utf8')),{mode:'strip'})]));
const exports=new Map();
for(const [f,s] of texts){
  exports.set(f,new Set([...s.matchAll(/^export\s+(?:async\s+)?(?:class|function|const|let|var)\s+(\w+)/gm)].map(m=>m[1])));
}
// The public entry re-exports the core modules. Resolve those names to a fixed point.
for(let pass=0;pass<files.length;pass++)for(const [f,s] of texts){
  for(const m of s.matchAll(/^export\s+\*\s+from\s+['"]\.\/([^'"]+)['"]/gm)){
    for(const name of exports.get(m[1]+'.ts')||[])exports.get(f).add(name);
  }
}
mkdirSync(out,{recursive:true});
for(const [f,original] of texts){
  let s=original.replace(/^(import|export)\s*\{([^}]+)\}\s*from\s*['"]\.\/([^'"]+)['"];?/gm,(_whole,kind,list,target)=>{
    const names=exports.get(target+'.ts');
    if(!names)throw new Error('Unresolved local module '+target);
    const kept=list.split(',').map(x=>x.trim()).filter(Boolean).filter(x=>names.has(x.split(/\s+as\s+/)[0]));
    return kept.length?`${kind} { ${kept.join(', ')} } from './${target}.js';`:'';
  });
  s=s.replace(/(\bfrom\s*['"]\.\/)([^'"]+)(['"])/g,(_m,a,b,c)=>a+(b.endsWith('.js')?b:b+'.js')+c);
  writeFileSync(path.join(out,f.replace(/\.ts$/,'.js')),s);
}
writeFileSync(path.dirname(out)+'/package.json','{"type":"module"}\n');
console.log(`offline-esm: ${files.length} production modules emitted`);
