// MIT. DOM support is bundled; no install step and no prebuilt production bundle.
import fs from 'node:fs';
import path from 'node:path';
import {pathToFileURL, fileURLToPath} from 'node:url';
import vm from 'node:vm';
import {Window} from './vendor/happy-dom/lib/index.js';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const target=process.argv[2];
if(!target || !fs.statSync(path.resolve(root,target),{throwIfNoEntry:false})?.isFile())throw Error('Missing test entry: '+target);

const window=new Window({url:'http://localhost/'});
const globals=['window','document','navigator','localStorage','getComputedStyle','MutationObserver','ResizeObserver','IntersectionObserver','CustomEvent','Event','MouseEvent','KeyboardEvent','InputEvent','CompositionEvent','ClipboardEvent','DataTransfer','DOMParser','HTMLElement','HTMLInputElement','HTMLTextAreaElement','Node','NodeFilter','Text','Range','DocumentFragment','requestAnimationFrame','cancelAnimationFrame','setTimeout','clearTimeout','setInterval','clearInterval'];
for(const key of globals){const v=window[key];Object.defineProperty(globalThis,key,{value:typeof v==='function'&&['getComputedStyle','requestAnimationFrame','cancelAnimationFrame','setTimeout','clearTimeout','setInterval','clearInterval'].includes(key)?v.bind(window):v,configurable:true,writable:true});}
const context=vm.createContext(window);
let refs;vm.runInNewContext(fs.readFileSync(path.join(root,'build/fragments/source-references.js'),'utf8'),{knockoutDebugCallback:x=>refs=x});
const files=['build/fragments/extern-pre.js','build/fragments/amd-pre.js',...refs,'build/fragments/amd-post.js','build/fragments/extern-post.js'];
vm.runInContext('var DEBUG=true;\n'+files.map(x=>fs.readFileSync(path.join(root,x),'utf8')).join('\n'),context);
globalThis.ko=window.ko;
let count=0,done=false;
globalThis.TaskCheck={equal(a,b,label){if(JSON.stringify(a)!==JSON.stringify(b))throw Error(label+': '+JSON.stringify(a)+' != '+JSON.stringify(b));count++;},done(){if(done||count<6)throw Error('Insufficient completed assertions');done=true;}};
try {await import(pathToFileURL(path.resolve(root,target)));if(!done)throw Error('Entry did not complete');if(target!=='task_support/baseline.mjs')await import('./consumer.mjs');console.log('DOM_PASS '+target+' assertions='+count);}
finally {await window.happyDOM.close();}
