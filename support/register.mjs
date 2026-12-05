import { registerHooks } from 'node:module';
import { readFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import ts from '../vendor/typescript/lib/typescript.js';
const sourceRoot=new URL('../src/',import.meta.url).href;
const preact=new URL('../vendor/preact/dist/preact.mjs',import.meta.url).href;
registerHooks({
 resolve(specifier,context,next) {
  if(specifier==='preact') return next(preact,context);
  if(specifier.startsWith('.') && context.parentURL?.startsWith(sourceRoot)) {
   const u=new URL(specifier,context.parentURL);
   if(!/\.[cm]?js$/.test(u.pathname) && existsSync(fileURLToPath(u)+'.js')) return next(u.href+'.js',context);
  }
  return next(specifier,context);
 },
 load(url,context,next) {
  if(url.startsWith(sourceRoot) && url.endsWith('.js')) {
   const source=readFileSync(new URL(url),'utf8');
   const result=ts.transpileModule(source,{fileName:fileURLToPath(url).replace(/\.js$/,'.jsx'),compilerOptions:{allowJs:true,jsx:ts.JsxEmit.React,jsxFactory:'createElement',target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ESNext,useDefineForClassFields:false},reportDiagnostics:true});
   const errors=(result.diagnostics||[]).filter(d=>d.category===ts.DiagnosticCategory.Error);
   if(errors.length) throw new Error(ts.formatDiagnosticsWithColorAndContext(errors,{getCurrentDirectory:()=>process.cwd(),getCanonicalFileName:f=>f,getNewLine:()=> '\n'}));
   return {format:'module',shortCircuit:true,source:result.outputText};
  }
  return next(url,context);
 }
});
