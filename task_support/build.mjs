import ts from '../vendor/typescript/lib/typescript.js';
import {readFileSync,writeFileSync,readdirSync,mkdirSync,rmSync,existsSync} from 'node:fs';
import path from 'node:path';
const root=process.cwd();
rmSync('.task-build',{recursive:true,force:true});
function walk(dir) {
  for(const item of readdirSync(dir,{withFileTypes:true})) {
    const file=path.join(dir,item.name);
    if(item.isDirectory()) walk(file);
    else if(file.endsWith('.ts')&&!file.endsWith('.d.ts')) {
      const compiled=ts.transpileModule(readFileSync(file,'utf8'),{fileName:file,reportDiagnostics:true,compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ES2022}});
      const errors=compiled.diagnostics?.filter(x=>x.category===ts.DiagnosticCategory.Error)||[];
      if(errors.length)throw Error(ts.formatDiagnosticsWithColorAndContext(errors,{getCanonicalFileName:x=>x,getCurrentDirectory:()=>root,getNewLine:()=> '\n'}));
      let js=compiled.outputText;
      js=js.replace(/(\bfrom\s*|\bimport\s*)(['"])([^'"]+)\2/g,(all,prefix,quote,spec)=>{
        let target;
        if(spec.startsWith('.')) {
          target=path.resolve(path.dirname(file),spec);
          if(!existsSync(target+'.ts')&&!existsSync(target)) target=path.join(target,'index');
          target=path.relative(path.dirname(path.resolve(file)),target).replace(/\.ts$/,'.js');
          if(!target.endsWith('.js')) target+='.js';
          if(!target.startsWith('.')) target='./'+target;
        } else if(['inferno','inferno-shared','inferno-vnode-flags'].includes(spec)) {
          target=path.relative(path.dirname(path.resolve(file)),path.join(root,'packages',spec,'src/index.js'));
          if(!target.startsWith('.'))target='./'+target;
        } else throw new Error('Unbundled import: '+spec+' in '+file);
        return prefix+quote+target+quote;
      });
      const out=path.join('.task-build',file.replace(/\.ts$/,'.js'));
      mkdirSync(path.dirname(out),{recursive:true});writeFileSync(out,js);
    }
  }
}
walk('packages');
console.log('INFERNO_SOURCE_BUILD');
