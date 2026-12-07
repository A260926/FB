// Local lifecycle probe only. No claim about browser focus or inert behavior.
import {strict as assert} from 'node:assert';
class Node extends EventTarget {
 constructor(id){super();this.id=id;this.attrs=new Map();this.style={};this.nodes=[];this.offsetParent={};const tokens=new Set();this.classList={contains:x=>tokens.has(x),add:x=>tokens.add(x),remove:x=>tokens.delete(x)};}
 setAttribute(k,v){this.attrs.set(k,String(v));}getAttribute(k){return this.attrs.get(k)??null;}hasAttribute(k){return this.attrs.has(k);}removeAttribute(k){this.attrs.delete(k);}focus(){document.activeElement=this;}
 querySelectorAll(){return this.nodes;}querySelector(){return null;}contains(el){return this===el||this.nodes.includes(el);}
}
const doc=new EventTarget();const opener=new Node('opener'),a=new Node('a'),b=new Node('b'),afirst=new Node('afirst'),alast=new Node('alast'),bfirst=new Node('bfirst');a.nodes=[afirst,alast];b.nodes=[bfirst];alast.setAttribute('data-micromodal-close','');
doc.activeElement=opener;doc.body=new Node('body');const map=new Map([opener,a,b,afirst,alast,bfirst].map(x=>[x.id,x]));doc.getElementById=id=>map.get(id)||null;globalThis.document=doc;globalThis.HTMLElement=Node;
const {default:M}=await import('../src/index.js');let shows=0,closes=0;M.initModal('a',{disableScroll:true,onShow:()=>shows++,onClose:()=>closes++});M.initModal('b',{disableScroll:true});
M.show('a');assert.equal(a.getAttribute('aria-hidden'),'false');assert(a.classList.contains('is-open'));assert.equal(document.activeElement,afirst);assert.equal(doc.body.style.overflow,'hidden');
alast.focus();const tab=Object.assign(new Event('keydown',{cancelable:true}),{key:'Tab'});a.dispatchEvent(tab);assert(tab.defaultPrevented);assert.equal(doc.activeElement,afirst);
M.show('b');assert.equal(document.activeElement,bfirst);M.close('b');assert.equal(document.activeElement,afirst);assert.equal(a.getAttribute('aria-hidden'),'false');assert.equal(doc.body.style.overflow,'hidden');
M.close('a');assert.equal(document.activeElement,opener);assert.equal(doc.body.style.overflow,'');assert.equal(a.getAttribute('aria-hidden'),'true');assert.equal(shows,1);assert.equal(closes,1);M.removeModal('a');M.removeModal('b');
console.log('PASS local-control assertions=15 layered=a,b,a,closed scroll-lock=preserved callbacks=1,1; browser interaction UNKNOWN');
