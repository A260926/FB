import assert from 'node:assert/strict';
import {installDOM} from './dom.mjs'; const doc=installDOM();
const api=await import('../esm/index.js'); const {el,mount,unmount,list,setChildren,place}=api;
const events=[]; class Row{constructor(){this.el=el('input');this.n=0}update(data,i,all,context){this.id=data.id;this.el.value=data.value;this.context=context;this.n++}onmount(){events.push('+'+this.id)}onunmount(){events.push('-'+this.id)}}
const root=el('main'),left=el('section'),right=el('section');mount(doc.body,root);setChildren(root,left,right);
const rows=list(left,Row,'id');rows.update([{id:'a',value:'A'},{id:'b',value:'B'}],'explicit');
const a=rows.lookup.a,b=rows.lookup.b;assert.equal(a.context,'explicit');assert.equal(a.el.isConnected,true);
rows.update([{id:'b',value:'B2'},{id:'a',value:'A2'}],'second');assert.equal(rows.views[1],a);assert.deepEqual(left.childNodes,[b.el,a.el]);
const before=events.length;mount(right,a);assert.equal(a.el.parentNode,right);assert.equal(a.el.isConnected,true);assert.deepEqual(events.slice(before),['-a','+a']);
unmount(right,a);assert.equal(a.el.isConnected,false);mount(right,a);assert.equal(a.el.value,'A2');
const slot=place(Row);mount(right,slot);slot.update(true,{id:'slot',value:'S'});assert.equal(slot.view.el.value,'S');slot.update(false);assert.equal(slot.view,null);
assert.equal(typeof api.createContext,'undefined');assert.equal(typeof api.provide,'undefined');assert.equal(typeof api.consume,'undefined');
console.log('BASELINE_OK keyed_identity=preserved explicit_context=second reparent_hooks=unmount,mount');
console.log('GAP inherited_context_api=absent; no target feature asserted');
