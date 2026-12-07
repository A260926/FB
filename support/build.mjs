import fs from 'node:fs';
import path from 'node:path';
import {createRequire} from 'node:module';
import {fileURLToPath} from 'node:url';
const require=createRequire(import.meta.url);
const ts=require('../node_modules/typescript/lib/typescript.js');
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
export function buildSource(){
  const definitions=[];
  function walk(dir){for(const name of fs.readdirSync(dir)){
    const file=path.join(dir,name); if(fs.statSync(file).isDirectory())walk(file);
    else if(/\.(ts|js)$/.test(name)&&!name.endsWith('.d.ts')){
      const key=path.relative(root,file).split(path.sep).join('/');
      const input=fs.readFileSync(file,'utf8');
      const code=name.endsWith('.ts')?ts.transpileModule(input,{fileName:key,compilerOptions:{target:ts.ScriptTarget.ES5,module:ts.ModuleKind.CommonJS,importHelpers:false,esModuleInterop:false,useDefineForClassFields:false}}).outputText:input;
      definitions.push(JSON.stringify(key)+':function(require,module,exports){\n'+code+'\n}');
    }
  }}
  walk(path.join(root,'src'));
  return `(function(){var modules={${definitions.join(',\n')}};var cache={};function load(key){if(cache[key])return cache[key].exports;var m=cache[key]={exports:{}};if(!modules[key])throw new Error('Missing module '+key);function req(name){if(name==='jquery')return window.jQuery;if(name==='moment')return window.moment;if(name==='tslib')return load('src/tslib-lite.js');var p=key.split('/');p.pop();name.split('/').forEach(function(v){if(v==='..')p.pop();else if(v!=='.')p.push(v)});var b=p.join('/');return load(modules[b]?b:modules[b+'.ts']?b+'.ts':b+'.js')}modules[key](req,m,m.exports);return m.exports}window.FullCalendar=load('src/main.ts');})();`;
}
export function writeBuild(){const file=path.join(root,'out/fullcalendar.js');fs.mkdirSync(path.dirname(file),{recursive:true});fs.writeFileSync(file,buildSource());return file;}
if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url))console.log('Built '+writeBuild());
