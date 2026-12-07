const fs = require('node:fs');
const path = require('node:path');
const ts = require('../vendor/typescript/typescript.js');
const root = path.resolve(__dirname,'..');
const source = path.join(root,'packages/router');
const out = path.join(root,'.build');
fs.mkdirSync(out,{recursive:true});
const names=fs.readdirSync(source).filter(n=>n.endsWith('.ts'));
const modules=[];
for(const name of names){
 const file=path.join(source,name);
 const result=ts.transpileModule(fs.readFileSync(file,'utf8'),{fileName:file,compilerOptions:{target:ts.ScriptTarget.ES2020,module:ts.ModuleKind.CommonJS},reportDiagnostics:true});
 const errors=(result.diagnostics||[]).filter(d=>d.category===ts.DiagnosticCategory.Error);
 if(errors.length)throw new Error(ts.formatDiagnosticsWithColorAndContext(errors,{getCurrentDirectory:()=>root,getCanonicalFileName:x=>x,getNewLine:()=> '\n'}));
 fs.writeFileSync(path.join(out,name.replace(/\.ts$/,'.js')),result.outputText);
 modules.push(JSON.stringify('./'+name.replace(/\.ts$/,''))+': function(module,exports,require){\n'+result.outputText+'\n}');
}
const bundle='(()=>{const modules={'+modules.join(',\n')+'};const cache={};function require(name){if(!modules[name])throw new Error("Unknown module "+name);if(cache[name])return cache[name].exports;const module=cache[name]={exports:{}};modules[name](module,module.exports,require);return module.exports;}window.RouterLib=require("./index");})();';
fs.writeFileSync(path.join(out,'browser.js'),bundle);
console.log(`BUILD remix router modules=${names.length}; TypeScript 5.8.3 offline`);
