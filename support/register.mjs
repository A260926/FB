import {registerHooks} from 'node:module';
import ts from 'typescript';
import fs from 'node:fs';
import {fileURLToPath} from 'node:url';
const src=new URL('../src/',import.meta.url), emitted=new Map();
// Program emission resolves type-only re-exports across source files. No files are written.
const program=ts.createProgram([fileURLToPath(new URL('index.ts',src))],{
 module:ts.ModuleKind.ES2022,target:ts.ScriptTarget.ES2022,moduleResolution:ts.ModuleResolutionKind.Bundler,
 skipLibCheck:true,noEmitOnError:false,rootDir:fileURLToPath(src),outDir:'/virtual-prosemirror-build'
});
program.emit(undefined,(_file,code,_bom,_error,sources)=>{if(sources?.[0])emitted.set(sources[0].fileName,code)});
registerHooks({
 resolve(specifier,context,next){
  if(specifier==='prosemirror-view')return {url:new URL('index.ts',src).href,shortCircuit:true};
  if(specifier.startsWith('.')&&context.parentURL?.startsWith(src.href)){
   const url=new URL(specifier,context.parentURL);
   for(const suffix of ['', '.ts', '.js'])if(fs.existsSync(fileURLToPath(url)+suffix))return {url:url.href+suffix,shortCircuit:true};
  }
  return next(specifier,context);
 },
 load(url,context,next){
  if(url.startsWith(src.href)&&url.endsWith('.ts')){
   const source=emitted.get(fileURLToPath(url));if(!source)throw new Error('No emitted production module: '+url);
   return {format:'module',source,shortCircuit:true};
  }
  return next(url,context);
 }
});
