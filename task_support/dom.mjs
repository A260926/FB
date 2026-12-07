import undom from '../vendor/undom/src/undom.js';
// Deterministic DOM host for production-source tests. No carousel/map logic here.
export function setupDOM() {
  const document=undom(), window=document.defaultView;
  const {Node,Element}=window;
  const nativeInsert=Node.prototype.insertBefore;
  Node.prototype.insertBefore=function(child,ref){
    if(child.nodeType===11){for(const n of [...child.childNodes]) nativeInsert.call(this,n,ref);return child;}
    return nativeInsert.call(this,child,ref);
  };
  Node.prototype.append=function(...nodes){for(const n of nodes)this.appendChild(typeof n==='string'?document.createTextNode(n):n);};
  Node.prototype.prepend=function(...nodes){for(const n of [...nodes].reverse())this.insertBefore(typeof n==='string'?document.createTextNode(n):n,this.firstChild);};
  Node.prototype.contains=function(n){while(n){if(n===this)return true;n=n.parentNode;}return false;};
  Node.prototype.getRootNode=function(){let n=this;while(n.parentNode)n=n.parentNode;return n;};
  Object.defineProperty(Node.prototype,'parentElement',{get(){return this.parentNode?.nodeType===1?this.parentNode:null;}});
  Object.defineProperty(Node.prototype,'isConnected',{get(){return document.contains(this);}});
  Object.defineProperty(Node.prototype,'ownerDocument',{get(){return document;}});
  Object.defineProperty(Element.prototype,'tagName',{get(){return this.nodeName;}});
  Object.defineProperty(Element.prototype,'classList',{get(){const el=this;const list=()=>new Set((el.className||'').split(/\s+/).filter(Boolean));return {
    add(...names){const s=list();names.forEach(x=>s.add(x));el.className=[...s].join(' ');},
    remove(...names){const s=list();names.forEach(x=>s.delete(x));el.className=[...s].join(' ');},
    contains(x){return list().has(x);},toggle(x,on){const s=list();on=on??!s.has(x);if(on)s.add(x);else s.delete(x);el.className=[...s].join(' ');return on;}
  };}});
  Element.prototype.matches=function(selector){return selector.split(',').some(s=>{s=s.trim();if(s[0]==='.')return this.classList.contains(s.slice(1));if(s[0]==='#')return this.id===s.slice(1);if(s[0]==='[')return this.getAttribute(s.slice(1,-1))!=null;if(s[0]===':')return false;return this.nodeName.toLowerCase()===s.toLowerCase();});};
  Element.prototype.querySelectorAll=function(selector){const out=[];const walk=n=>{for(const c of n.children){if(c.matches(selector))out.push(c);walk(c);}};walk(this);return out;};
  Element.prototype.querySelector=function(selector){return this.querySelectorAll(selector)[0]||null;};
  Element.prototype.closest=function(selector){for(let e=this;e?.matches;e=e.parentNode)if(e.matches(selector))return e;return null;};
  Element.prototype.hasAttribute=function(n){return this.getAttribute(n)!=null;};
  Element.prototype.focus=function(){document.activeElement=this;};Element.prototype.blur=function(){document.activeElement=document.body;};
  Element.prototype.getBoundingClientRect=function(){return {x:this._left||0,y:this._top||0,left:this._left||0,top:this._top||0,right:(this._left||0)+this.offsetWidth,bottom:(this._top||0)+this.offsetHeight,width:this.offsetWidth,height:this.offsetHeight};};
  for(const [prop,key] of [['offsetWidth','width'],['offsetHeight','height'],['clientWidth','width'],['clientHeight','height']])Object.defineProperty(Element.prototype,prop,{get(){return this['_'+key]??(parseFloat(this.style[key])||0);},configurable:true});
  for(const prop of ['offsetLeft','offsetTop','clientLeft','clientTop'])Object.defineProperty(Element.prototype,prop,{get(){return 0;}});
  Object.defineProperty(Element.prototype,'innerHTML',{get(){return this._html||'';},set(s){this._html=String(s);for(const c of [...this.childNodes])c.remove();}});
  document.createDocumentFragment=()=>new Node(11,'#fragment');document.getElementById=id=>document.querySelector('#'+id);
  document.readyState='loading';document.activeElement=document.body;
  Element.prototype.replaceChildren=function(...nodes){for(const c of [...this.childNodes])c.remove();this.append(...nodes);};
  const add=Element.prototype.addEventListener, remove=Element.prototype.removeEventListener; const objects=new WeakMap();
  Element.prototype.addEventListener=function(type,fn,...rest){if(typeof fn!=='function'){const obj=fn;if(!objects.has(obj))objects.set(obj,e=>obj.handleEvent(e));fn=objects.get(obj);}add.call(this,type,fn,...rest);};
  Element.prototype.removeEventListener=function(type,fn,...rest){remove.call(this,type,objects.get(fn)||fn,...rest);};
  class ImageElement extends Element {constructor(){super(1,'IMG');}}
  const create=document.createElement.bind(document);document.createElement=tag=>String(tag).toLowerCase()==='img'?new ImageElement():create(tag);
  window.HTMLElement=window.HTMLDivElement=Element;window.HTMLImageElement=window.Image=ImageElement; window.SVGElement=Element;
  window.console=console;window.devicePixelRatio=1;window.screen={deviceXDPI:96,logicalXDPI:96};
  window.navigator={userAgent:'deterministic-dom',platform:'Node',maxTouchPoints:0};
  window.addEventListener=(...a)=>document.addEventListener(...a);window.removeEventListener=(...a)=>document.removeEventListener(...a);
  window.getComputedStyle=el=>new Proxy({...el.style,width:el.style.width||el.offsetWidth+'px',height:el.style.height||el.offsetHeight+'px',display:el.style.display||'block',position:el.style.position||'relative',boxSizing:el.style.boxSizing||'border-box'}, {get:(o,k)=>o[k]??'0px'});
  const frames=new Map();let frameId=0;
  window.requestAnimationFrame=cb=>{frames.set(++frameId,cb);return frameId;};window.cancelAnimationFrame=id=>frames.delete(id);
  window.matchMedia=()=>({matches:false,addEventListener(){},removeEventListener(){}});
  class ResizeObserver {observe(){} unobserve(){} disconnect(){}}
  Object.assign(window,{setTimeout,clearTimeout,ResizeObserver,performance});
  const globals={window,document,HTMLElement:Element,HTMLImageElement:window.HTMLImageElement,HTMLDivElement:Element,Image:window.Image,Element,Node,SVGElement:Element,Event:window.Event,getComputedStyle:window.getComputedStyle,requestAnimationFrame:window.requestAnimationFrame,cancelAnimationFrame:window.cancelAnimationFrame,ResizeObserver};
  for(const [k,v] of Object.entries(globals))Object.defineProperty(globalThis,k,{value:v,writable:true,configurable:true});
  Object.defineProperty(globalThis,'navigator',{value:window.navigator,configurable:true});
  return {window,document,frames,frame(time=0){const work=[...frames.values()];frames.clear();for(const cb of work)cb(time);},box(el,w,h=100){el._width=w;el._height=h;return el;},event(type,props={}){return Object.assign(new window.Event(type,{bubbles:true,cancelable:true}),props);}};
}
