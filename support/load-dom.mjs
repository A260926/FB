import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {createRequire} from 'node:module';
import {Window} from '../vendor/node_modules/happy-dom/lib/index.js';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const require=createRequire(import.meta.url);
const ts=require(path.join(root,'vendor/typescript/typescript.js'));
export const window=new Window({url:'http://localhost/'});
for(const name of ['document','Node','NodeList','HTMLElement','Element','CustomEvent','Event','KeyboardEvent','MouseEvent','getComputedStyle','requestAnimationFrame','cancelAnimationFrame'])globalThis[name]=typeof window[name]==='function'&&!/^[A-Z]/.test(name)?window[name].bind(window):window[name];
globalThis.window=window;
const modules=new Map();
function resolve(spec,from){let p=spec.startsWith('shared/')?path.join(root,'src',spec):spec.startsWith('/')?path.join(root,spec):path.resolve(path.dirname(from),spec);
 for(const q of [p,p+'.js',p+'.ts',p+'/index.js',p+'/index.ts',p.replace(/\.js$/,'.ts')])if(fs.existsSync(q)&&fs.statSync(q).isFile())return q;
 throw Error('Unresolved '+spec+' from '+from);}
export function load(spec,from=path.join(root,'entry.js')){const id=resolve(spec,from);if(modules.has(id))return modules.get(id).exports;const m={exports:{}};modules.set(id,m);
 const output=ts.transpileModule(fs.readFileSync(id,'utf8'),{fileName:id,compilerOptions:{target:ts.ScriptTarget.ES2020,module:ts.ModuleKind.CommonJS,experimentalDecorators:false,esModuleInterop:true}}).outputText;
 new Function('module','exports','require',output)(m,m.exports,s=>load(s,id));return m.exports;}
