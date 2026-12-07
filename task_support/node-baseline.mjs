import {Window} from '../tests/runtime/node_modules/happy-dom/lib/index.js';
import {readFile} from 'node:fs/promises';import assert from 'node:assert/strict';
const win=new Window({url:'http://localhost/',settings:{enableJavaScriptEvaluation:true}});
const globals=['window','document','navigator','customElements','HTMLElement','Element','Node','Text','Document','MutationObserver','Range','getComputedStyle','requestAnimationFrame','cancelAnimationFrame','HTMLInputElement'];
for(const key of globals){const value=key==='window'?win:win[key];Object.defineProperty(globalThis,key,{configurable:true,value:typeof value==='function'&&['getComputedStyle','requestAnimationFrame','cancelAnimationFrame'].includes(key)?value.bind(win):value});}
try{win.eval(await readFile(new URL('../vendor/trix/trix.js',import.meta.url),'utf8'));globalThis.Trix=win.Trix;
 await new Promise(r=>setTimeout(r,10));let count=0;const {run}=await import('../tests/baseline.mjs');const result=await run((actual,expected,message)=>{count++;assert.deepEqual(actual,expected,message);});assert.equal(count,12);
 console.log('TRIX_NODE_BASELINE_PASS checks='+count+' '+JSON.stringify(result)+' runtime=happy-dom-20.8.4');
}finally{await win.happyDOM.close();}
