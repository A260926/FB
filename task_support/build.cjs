const fs=require('node:fs'),path=require('node:path');
const ts=require('../vendor/typescript/typescript.js');
function build(dir){for(const entry of fs.readdirSync(dir,{withFileTypes:true})){
 const file=path.join(dir,entry.name);if(entry.isDirectory()){build(file);continue;}
 if(!file.endsWith('.ts')||file.endsWith('.d.ts'))continue;
 const out=path.join('.task-build',file.replace(/\.ts$/,'.js'));
 const result=ts.transpileModule(fs.readFileSync(file,'utf8'),{fileName:file,reportDiagnostics:true,compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.CommonJS}});
 const errors=(result.diagnostics||[]).filter(x=>x.category===ts.DiagnosticCategory.Error);
 if(errors.length)throw new Error(errors.map(x=>ts.flattenDiagnosticMessageText(x.messageText,'\n')).join('\n'));
 fs.mkdirSync(path.dirname(out),{recursive:true});fs.writeFileSync(out,result.outputText);
}}
fs.rmSync('.task-build/src',{recursive:true,force:true});build('src');
