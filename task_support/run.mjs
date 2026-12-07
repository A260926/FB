// MIT. DOM support is bundled; no install step and no prebuilt production bundle.
import fs from 'node:fs';
import path from 'node:path';
import {pathToFileURL, fileURLToPath} from 'node:url';
import {register} from 'node:module';
import {Window} from './vendor/happy-dom/lib/index.js';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const target=process.argv[2];
if(!target || !fs.statSync(path.resolve(root,target),{throwIfNoEntry:false})?.isFile())throw Error('Missing test entry: '+target);
register('./loader.mjs',import.meta.url);
const window=new Window({url:'http://localhost/'});
const globals=['window','document','navigator','localStorage','getComputedStyle','MutationObserver','ResizeObserver','IntersectionObserver','CustomEvent','Event','MouseEvent','KeyboardEvent','InputEvent','CompositionEvent','ClipboardEvent','DataTransfer','DOMParser','HTMLElement','HTMLInputElement','HTMLTextAreaElement','Node','NodeFilter','Text','Range','DocumentFragment','requestAnimationFrame','cancelAnimationFrame','setTimeout','clearTimeout','setInterval','clearInterval'];
for(const key of globals){const v=window[key];Object.defineProperty(globalThis,key,{value:typeof v==='function'&&['getComputedStyle','requestAnimationFrame','cancelAnimationFrame','setTimeout','clearTimeout','setInterval','clearInterval'].includes(key)?v.bind(window):v,configurable:true,writable:true});}
let count=0,done=false;
globalThis.TaskCheck={equal(a,b,label){if(JSON.stringify(a)!==JSON.stringify(b))throw Error(label+': '+JSON.stringify(a)+' != '+JSON.stringify(b));count++;},done(){if(done||count<6)throw Error('Insufficient completed assertions');done=true;}};
try {await import(pathToFileURL(path.resolve(root,target)));if(!done)throw Error('Entry did not complete');if(target!=='task_support/baseline.mjs')await import('./consumer.mjs');console.log('DOM_PASS '+target+' assertions='+count);}
finally {await window.happyDOM.close();}
