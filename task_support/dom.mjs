import {JSDOM} from '../.task-deps/node_modules/jsdom/lib/api.js';
export function setupDOM(){
 const dom=new JSDOM('<!doctype html><html><body></body></html>',{url:'http://localhost/',pretendToBeVisual:true});const window=dom.window;
 for(const k of ['window','document','navigator','HTMLElement','HTMLSelectElement','HTMLOptionElement','HTMLInputElement','Element','Node','NodeList','HTMLCollection','Document','CustomEvent','Event','FocusEvent','MouseEvent','PointerEvent','ShadowRoot','SVGElement','DocumentFragment','Option'])if(window[k])Object.defineProperty(globalThis,k,{value:window[k],configurable:true,writable:true});
 globalThis.getComputedStyle=window.getComputedStyle.bind(window);
 let queue=[];globalThis.requestAnimationFrame=fn=>(queue.push(fn),queue.length);globalThis.cancelAnimationFrame=()=>{};
 return {window,flush(){let n=0;while(queue.length){if(++n>100)throw Error('RAF never settled');const batch=queue;queue=[];batch.forEach(fn=>fn(n));}},takeFrames(){const r=queue;queue=[];return r;},close:()=>window.close()};
}
export function rectangle(left,top,width,height){return {x:left,y:top,left,top,width,height,right:left+width,bottom:top+height,toJSON(){return this;}};}
