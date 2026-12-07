import {createRequire} from 'node:module';
const require = createRequire(import.meta.url);
const domino = require('../vendor/domino/lib/index.js');
const native = domino.createWindow('<!doctype html><html><body></body></html>');
export const window = Object.create(native);
export const document = native.document;
for (const [key,value] of Object.entries({window,document,HTMLElement:window.HTMLElement,Element:window.Element,Node:window.Node,Event:window.Event,MouseEvent:window.MouseEvent,CustomEvent:window.CustomEvent,navigator:{userAgent:'deterministic tabulator DOM'}})) {
  Object.defineProperty(globalThis,key,{value,writable:true,configurable:true});
}
// Domino supplies real DOM mutation and events, but no CSS layout. These generic
// block/row/column metrics are test geometry, not a browser layout implementation.
const cls=(el,name)=>el.classList?.contains(name);
const px=value=>typeof value==='string'&&value.endsWith('px')?parseFloat(value)||0:0;
const num=value=>parseFloat(value)||0;
const hidden=el=>el.style?.display==='none';
function width(el) {
  if(hidden(el))return 0;
  if(px(el.style?.width))return px(el.style.width);
  if(cls(el,'tabulator-cell')||cls(el,'tabulator-col'))return 160;
  return el.parentElement?width(el.parentElement):640;
}
function height(el) {
  if(hidden(el))return 0;
  if(px(el.style?.height))return px(el.style.height);
  if(cls(el,'tabulator-row')||cls(el,'tabulator-cell'))return 24;
  if(cls(el,'tabulator-header')||cls(el,'tabulator-headers')||cls(el,'tabulator-col'))return 28;
  if(cls(el,'tabulator-tableholder'))return Math.max(1,height(el.parentElement)-28);
  if(cls(el,'tabulator-table'))return Math.max(px(el.style.minHeight),Array.from(el.children).reduce((n,e)=>n+height(e),0)+px(el.style.paddingTop)+px(el.style.paddingBottom));
  if(el.tagName==='BODY'||el.tagName==='HTML')return 800;
  return Math.max(px(el.style?.minHeight),Array.from(el.children||[]).reduce((n,e)=>n+height(e),0));
}
function offset(el,axis) {
  if(el.style?.position==='absolute'||el.style?.position==='fixed')return num(el.style[axis==='y'?'top':'left']);
  const parent=el.parentElement;
  if(!parent)return 0;
  if(axis==='x') {
    if(cls(el,'tabulator-cell')||cls(el,'tabulator-col')) {
      let x=0;for(let s=el.previousElementSibling;s;s=s.previousElementSibling)x+=width(s);return x;
    }
    return 0;
  }
  if(cls(parent,'tabulator-row')||cls(parent,'tabulator-headers'))return 0;
  let y=px(parent.style?.paddingTop);
  for(let s=el.previousElementSibling;s;s=s.previousElementSibling)y+=height(s);
  return y;
}
function position(el) {
  let x=0,y=0;
  for(let e=el;e&&e.nodeType===1;e=e.parentElement) {
    x+=offset(e,'x');y+=offset(e,'y');
    const transform=e.style?.transform||'';
    const ty=transform.match(/translateY\(([-.\d]+)px\)/);
    const xy=transform.match(/translate\(([-.\d]+)px,\s*([-.\d]+)px\)/);
    if(ty)y+=num(ty[1]);if(xy){x+=num(xy[1]);y+=num(xy[2]);}
    if(e.parentElement){x-=e.parentElement.scrollLeft||0;y-=e.parentElement.scrollTop||0;}
  }
  return {x,y};
}
const proto=window.HTMLElement.prototype;
Object.defineProperty(proto,'isConnected',{get(){return document.documentElement.contains(this)},configurable:true});
for(const [key,fn]of Object.entries({offsetWidth:width,clientWidth:width,offsetHeight:height,clientHeight:height,offsetTop:e=>offset(e,'y'),offsetLeft:e=>offset(e,'x'),scrollWidth:e=>Math.max(width(e),...Array.from(e.children).map(width)),scrollHeight:e=>cls(e,'tabulator-tableholder')?Math.max(height(e),height(e.querySelector('.tabulator-table'))):height(e)})) {
  Object.defineProperty(proto,key,{get(){return fn(this)},configurable:true});
}
Object.defineProperty(proto,'offsetParent',{get(){return hidden(this)?null:this.parentElement},configurable:true});
proto.getBoundingClientRect=function(){const {x,y}=position(this),w=width(this),h=height(this);return {x,y,left:x,top:y,right:x+w,bottom:y+h,width:w,height:h,toJSON(){return {...this}}};};
proto.getClientRects=function(){return this.isConnected&&!hidden(this)?[this.getBoundingClientRect()]:[];};
proto.scrollTo=function(x,y){if(typeof x==='object'){this.scrollLeft=x.left??this.scrollLeft;this.scrollTop=x.top??this.scrollTop;}else{this.scrollLeft=x;this.scrollTop=y;}this.dispatchEvent(new window.Event('scroll'));};
proto.scrollIntoView=function(){};
const computed=el=>new Proxy(el.style,{get(target,key){if(key==='getPropertyValue')return name=>target.getPropertyValue(name)||'0px';return target[key]||({display:'block',position:'static',overflow:'visible',boxSizing:'border-box'}[key]??'0px')}});
Object.defineProperty(window,'getComputedStyle',{value:computed});globalThis.getComputedStyle=computed;
let seq=0;const frames=new Map();
window.requestAnimationFrame=globalThis.requestAnimationFrame=fn=>{const id=++seq;frames.set(id,fn);return id;};
window.cancelAnimationFrame=globalThis.cancelAnimationFrame=id=>frames.delete(id);
export function flushFrames(limit=40) {for(let i=0;frames.size;i++){if(i===limit)throw Error('animation frames did not settle');const batch=[...frames];frames.clear();for(const[,fn]of batch)fn(i*16);}}
export async function settle(){await new Promise(resolve=>setTimeout(resolve,0));flushFrames();await Promise.resolve();}
export function element(w=640,h=220){const e=document.createElement('div');e.style.width=w+'px';e.style.height=h+'px';document.body.appendChild(e);return e;}
export async function scroll(table,top,left=0){const el=table.rowManager.element;el.scrollTop=top;el.scrollLeft=left;el.dispatchEvent(new window.Event('scroll'));await settle();}
