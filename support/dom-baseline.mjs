import {createRequire} from 'node:module';
import {pathToFileURL} from 'node:url';
import {build} from './dom-build.mjs';
const require=createRequire(new URL('./tools/package.json',import.meta.url));const {JSDOM}=require('jsdom');
const out=await build();
const dom=new JSDOM('<!doctype html><div id="area"></div>',{url:'http://localhost/',pretendToBeVisual:true});
const {window}=dom;for(const name of ['window','document','HTMLElement','Element','Node','Event','CustomEvent','MouseEvent','navigator','getComputedStyle'])Object.defineProperty(globalThis,name,{value:name==='window'?window:window[name],configurable:true});
function rect(el){
 const list=el.closest?.('.list');if(!list)return {x:0,y:0,left:0,top:0,width:800,height:600,right:800,bottom:600};
 const left=list.id==='a'?15:265;const i=el===list?-1:Array.from(list.children).indexOf(el.closest('.card'));
 const top=i<0?15:15+i*40;const height=i<0?160:40;return {x:left,y:top,left,top,width:220,height,right:left+220,bottom:top+height};
}
window.Element.prototype.getBoundingClientRect=function(){return rect(this);};
for(const [name,key]of [['offsetWidth','width'],['offsetHeight','height'],['clientWidth','width'],['clientHeight','height']])Object.defineProperty(window.HTMLElement.prototype,name,{get(){return rect(this)[key];},configurable:true});
window.document.elementFromPoint=(x,y)=>{
 for(const list of document.querySelectorAll('.list')){const r=rect(list);if(x>=r.left&&x<r.right&&y>=r.top&&y<r.bottom){return [...list.children].find(el=>{const c=rect(el);return y>=c.top&&y<c.bottom;})||list;}}
 return document.body;
};
window.scrollTo=()=>{};
const {default:Sortable}=await import(pathToFileURL(out+'/src/Sortable.js'));
const {RevertOnSpill,RemoveOnSpill}=await import(pathToFileURL(out+'/plugins/OnSpill/OnSpill.js'));Sortable.mount(RevertOnSpill,RemoveOnSpill);
const sleep=ms=>new Promise(r=>setTimeout(r,ms));
const mouse=(el,type,p,buttons)=>el.dispatchEvent(new window.MouseEvent(type,{bubbles:true,cancelable:true,clientX:p.x,clientY:p.y,button:0,buttons,view:window}));
const drag=async(el,end)=>{
 const r=rect(el),start={x:r.x+r.width/2,y:r.y+r.height/2};mouse(el,'mousedown',start,1);await sleep(50);
 mouse(document,'mousemove',{x:start.x+7,y:start.y+7},1);await sleep(80);
 for(let i=1;i<=12;i++){mouse(document,'mousemove',{x:start.x+(end.x-start.x)*i/12,y:start.y+(end.y-start.y)*i/12},1);await sleep(20);}
 await sleep(160);mouse(document,'mouseup',end,0);await sleep(50);
};
let assertions=0;const records=[];const check=(truth,message)=>{if(!truth)throw Error(message);assertions++;records.push(message);};
try{
 const {run}=await import(pathToFileURL(out+'/support/baseline.browser.js'));await run({Sortable,check,drag});
 console.log(JSON.stringify({ok:true,environment:'jsdom; deterministic rectangles and hit-test for normal fallback flow',assertions,records},null,2));
}finally{dom.window.close();}
