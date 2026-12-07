import {createRequire} from 'node:module';
const require = createRequire(import.meta.url);
const domino = require('../vendor/domino/lib/index.js');
const nativeWindow = domino.createWindow('<!doctype html><html><body></body></html>');
export const window = Object.create(nativeWindow);
export const document = window.document;
for (const [key, value] of Object.entries({window,document,HTMLElement:window.HTMLElement,Element:window.Element,Node:window.Node,Event:window.Event,MouseEvent:window.MouseEvent,CustomEvent:window.CustomEvent,navigator:{userAgent:'domino harness'}})) {
  Object.defineProperty(globalThis,key,{value,writable:true,configurable:true});
}
// Test-only geometry. Domino owns DOM mutation/events; it does not implement CSS layout.
const size=(el,axis)=>{
  if(el.style.display==='none')return 0;
  const raw=el.style[axis]; if(raw && raw.endsWith('px'))return Number.parseFloat(raw)||0;
  if(axis==='width' && el.classList.contains('splitbar-vertical'))return 5;
  if(axis==='height'){
    if(el.classList.contains('splitbar-horizontal'))return 5;
    if(el.classList.contains('panel-titlebar')||el.classList.contains('tab-handle-list-container'))return 20;
    if(el.classList.contains('tab-handle-content-seperator'))return 1;
  }
  return axis==='width'?800:300;
};
for(const [key,axis] of [['clientWidth','width'],['offsetWidth','width'],['scrollWidth','width'],['clientHeight','height'],['offsetHeight','height'],['scrollHeight','height']]){
  Object.defineProperty(window.HTMLElement.prototype,key,{get(){return size(this,axis)},configurable:true});
}
Object.defineProperty(window.HTMLElement.prototype,'offsetParent',{get(){return this.style.display==='none'?null:this.parentElement},configurable:true});
window.HTMLElement.prototype.getBoundingClientRect=function(){const width=size(this,'width'),height=size(this,'height');return {left:0,top:0,right:width,bottom:height,width,height,x:0,y:0}};
window.HTMLElement.prototype.scrollTo=function(x,y){this.scrollLeft=x;this.scrollTop=y};
window.HTMLElement.prototype.scrollIntoView=function(){};
const computed=el=>new Proxy(el.style,{get(target,key){if(key==='getPropertyValue')return name=>target.getPropertyValue(name)||'0px';return target[key]||({display:'block',position:'static',overflow:'visible',boxSizing:'border-box'}[key]??'0px')}});
Object.defineProperty(window,"getComputedStyle",{value:computed});globalThis.getComputedStyle=computed;
window.requestAnimationFrame=globalThis.requestAnimationFrame=fn=>setTimeout(()=>fn(Date.now()),0);
window.cancelAnimationFrame=globalThis.cancelAnimationFrame=clearTimeout;
export function element(tag='div',width=800,height=300){const el=document.createElement(tag);el.style.width=width+'px';el.style.height=height+'px';document.body.appendChild(el);return el}
