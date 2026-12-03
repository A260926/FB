import fs from 'node:fs';
import path from 'node:path';
import { stripTypeScriptTypes } from 'node:module';
const base=process.cwd(), out=path.join(base,'.task-build');
fs.mkdirSync(out,{recursive:true});
const roots=JSON.parse(fs.readFileSync('task_support/build-roots.json','utf8'));
function files(p){if(!fs.existsSync(p))return [];return fs.statSync(p).isDirectory()?fs.readdirSync(p).flatMap(x=>files(path.join(p,x))):[p]}
function resolve(spec,original){
 if(!spec.startsWith('.')){const alias=path.join(base,'src',spec);if(fs.existsSync(alias)||fs.existsSync(alias+'.js'))spec=path.relative(path.dirname(original),alias);else return spec;if(!spec.startsWith('.'))spec='./'+spec;}
 let target=path.resolve(path.dirname(original),spec), candidates=[target,target+'.js',target+'.ts',path.join(target,'index.js'),path.join(target,'index.ts')];
 if(target.endsWith('.js'))candidates.push(target.slice(0,-3)+'.ts');
 const found=candidates.find(x=>fs.existsSync(x)&&fs.statSync(x).isFile());if(!found)return spec;
 let rel=path.relative(path.dirname(original),found).replaceAll(path.sep,'/').replace(/\.ts$/,'.js');if(found.endsWith('.json'))rel+='.js';if(!rel.startsWith('.'))rel='./'+rel;return rel;
}
const typeNames=new Set(),valueNames=new Set();
for(const source of roots.flatMap(x=>files(path.resolve(x))).filter(x=>x.endsWith('.ts')&&!x.endsWith('.d.ts'))){const text=fs.readFileSync(source,'utf8');for(const m of text.matchAll(/export\s+(?:declare\s+)?(?:interface|type)\s+([\w$]+)/g))typeNames.add(m[1]);for(const m of text.matchAll(/export\s+(?:abstract\s+)?(?:class|function|const|let|var|enum)\s+([\w$]+)/g))valueNames.add(m[1]);}
const erased=new Set([...typeNames].filter(x=>!valueNames.has(x)));
for(const original of roots.flatMap(x=>files(path.resolve(x)))){
 if(original.endsWith('.css')){const dest=path.join(out,path.relative(base,original));fs.mkdirSync(path.dirname(dest),{recursive:true});fs.copyFileSync(original,dest);continue;}
 if(!/\.(js|mjs|ts|json)$/.test(original)||original.endsWith('.d.ts'))continue;
 const rel=path.relative(base,original), dest=path.join(out,rel.replace(/\.ts$/,'.js')+(original.endsWith('.json')?'.js':''));fs.mkdirSync(path.dirname(dest),{recursive:true});
 let code=fs.readFileSync(original,'utf8');
 if(original.endsWith('.json')){const obj=JSON.parse(code);code='export default '+JSON.stringify(obj)+';\n'+Object.entries(obj).filter(([k])=>/^[$A-Z_a-z][$\w]*$/.test(k)).map(([k,v])=>'export const '+k+'='+JSON.stringify(v)+';').join('\n');}
 else {
  if(original.endsWith('/multimap/multimap.ts'))code=code.replace('<V[]>[]','[]');
  if(original.endsWith('.ts'))code=code.replace(/(import|export)\s*\{([^}]+)\}\s*from\s*(['"])([^'"]+)\3;?/g,(all,kind,names,quote,spec)=>{const keep=names.split(',').map(x=>x.trim()).filter(x=>x&&!erased.has(x.replace(/^type\s+/,'').split(/\s+as\s+/)[0]));return keep.length?kind+' {'+keep.join(',')+'} from '+quote+spec+quote+';':'';});
  if(original.endsWith('.ts'))code=stripTypeScriptTypes(code,{mode:'strip',sourceMap:false});
  code=code.replace(/import\s+['"]([^'"]+\.css)['"];?/g,(_all,spec)=>'{ const link=document.createElement("link");link.rel="stylesheet";link.href=new URL('+JSON.stringify(spec)+',import.meta.url);document.head.appendChild(link); }');
  code=code.replace(/((?:from\s*|import\s*|import\(\s*)['"])([^'"]+)(['"])/g,(all,start,spec,end)=>start+resolve(spec,original)+end);
 }
 fs.writeFileSync(dest,code);
}
if(fs.existsSync('build/fragments/source-references.js')){
 let sources;Function('knockoutDebugCallback',fs.readFileSync('build/fragments/source-references.js','utf8'))(x=>sources=x);
 fs.writeFileSync(path.join(out,'knockout.js'),'var DEBUG=true,jQueryInstance=window.jQuery,amdRequire=window.require;\n'+sources.map(x=>fs.readFileSync(x,'utf8')).join('\n')+'\nwindow.ko=ko;');
}
console.log('SOURCE_PREPARED');
