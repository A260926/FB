const fs=require('node:fs');
const os=require('node:os');
const path=require('node:path');
const ts=require('../vendor/typescript/lib/typescript.js');
const domino=require('../vendor/domino');
const root=path.resolve(__dirname,'..');
const mode=process.argv[2]||'baseline';
if(!['baseline','target'].includes(mode)) throw Error('usage: node tools/run.cjs baseline|target');
const temporary=fs.mkdtempSync(path.join(os.tmpdir(),'snabbdom-domino-'));
try {
  function compile(dir) {
    for(const ent of fs.readdirSync(path.join(root,dir),{withFileTypes:true})) {
      const rel=path.join(dir,ent.name);
      if(ent.isDirectory()) compile(rel);
      else if(/\.(ts|js)$/.test(ent.name)) {
        const out=path.join(temporary,rel.startsWith('src/')?'build/'+rel.slice(4).replace(/\.ts$/,'.js'):rel);
        fs.mkdirSync(path.dirname(out),{recursive:true});
        const result=ts.transpileModule(fs.readFileSync(path.join(root,rel),'utf8'),{
          compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2020,allowJs:true},fileName:rel});
        fs.writeFileSync(out,result.outputText);
      }
    }
  }
  compile('src');compile('workbench');
  const window=domino.createWindow('<!doctype html><html><body></body></html>');
  global.window=window;global.document=window.document;
  if(!fs.existsSync(path.join(temporary,'workbench',mode+'.js'))) throw Error('Add workbench/target.js with behavior checks; no future feature is bundled.');
  const result=require(path.join(temporary,'workbench',mode+'.js')).run();
  if(result&&typeof result.then==='function') throw Error('run() must be synchronous; use a deterministic clock for asynchronous logic.');
  console.log(result.join('\n'));
} finally {fs.rmSync(temporary,{recursive:true,force:true});}
