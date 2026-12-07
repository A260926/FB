import {createRequire} from 'node:module';
import {readdir,readFile,mkdir,writeFile} from 'node:fs/promises';
const require=createRequire(import.meta.url);
const ts=require('../vendor/typescript/typescript.js');
export async function build() {
  await mkdir('build',{recursive:true});
  const files=(await readdir('src')).filter(f=>f.endsWith('.ts'));
  for(const file of files) {
    const code=await readFile(`src/${file}`,'utf8');
    const result=ts.transpileModule(code,{fileName:file,reportDiagnostics:true,compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ES2022}});
    const errors=(result.diagnostics??[]).filter(d=>d.category===ts.DiagnosticCategory.Error);
    if(errors.length)throw new Error(ts.formatDiagnosticsWithColorAndContext(errors,{getCurrentDirectory:()=>process.cwd(),getCanonicalFileName:x=>x,getNewLine:()=> '\n'}));
    const js=result.outputText.replace(/(\bfrom\s*['"])(\.\.?\/[^'"]+)(['"])/g,(_,a,b,c)=>a+(b.endsWith('.js')?b:b+'.js')+c);
    await writeFile(`build/${file.replace(/\.ts$/,'.js')}`,js);
  }
}
if(process.argv[1]===new URL(import.meta.url).pathname)await build();
