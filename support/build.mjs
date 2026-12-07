import fs from 'node:fs';
import path from 'node:path';
fs.rmSync('.build',{recursive:true,force:true});
function visit(dir){for(const e of fs.readdirSync(dir,{withFileTypes:true})){
 const p=path.join(dir,e.name);if(e.isDirectory()){visit(p);continue;}if(!p.endsWith('.js'))continue;
 let code=fs.readFileSync(p,'utf8').replace(/^import\s*['"]\.\/index\.less['"];?\s*$/mg,'');
 code=code.replace(/((?:from\s*|import\s*)["'])(\.[^"']+)(["'])/g,(all,a,b,c)=>{
  const f=path.resolve(path.dirname(p),b);const ext=fs.existsSync(f+'.js')?'.js':fs.existsSync(path.join(f,'index.js'))?'/index.js':'';
  return a+b+ext+c;
 });
 const out=path.join('.build',p);fs.mkdirSync(path.dirname(out),{recursive:true});fs.writeFileSync(out,code);
}}
visit('src');console.log('BUILD_SOURCE_OK');
