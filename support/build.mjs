import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
const compiler={exports:{}};
vm.runInNewContext(fs.readFileSync('vendor/typescript/typescript.js','utf8'),{module:compiler,exports:compiler.exports});
const ts=compiler.exports;
fs.rmSync('.build',{recursive:true,force:true});
function visit(dir){for(const e of fs.readdirSync(dir,{withFileTypes:true})){
 const p=path.join(dir,e.name);if(e.isDirectory()){visit(p);continue;}
 if(!p.endsWith('.ts')||p.endsWith('.d.ts'))continue;
 let code=ts.transpileModule(fs.readFileSync(p,'utf8'),{compilerOptions:{module:ts.ModuleKind.ES2020,target:ts.ScriptTarget.ES2020}}).outputText;
 code=code.replace(/((?:from\s*|import\s*)["'])(\.[^"']+)(["'])/g,(all,a,b,c)=>{
  const f=path.resolve(path.dirname(p),b);return a+b+(fs.existsSync(f+'.ts')?'.js':'/index.js')+c;
 });
 const out=path.join('.build',p.replace(/\.ts$/,'.js'));fs.mkdirSync(path.dirname(out),{recursive:true});fs.writeFileSync(out,code);
}}
visit('src');console.log('BUILD_SOURCE_OK');
