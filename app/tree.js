import {h,text,patch} from '../vendor/superfine/index.js';
export const fixture = () => ({id:'root',label:'Workspace',children:[
 {id:'docs',label:'Documents',children:[{id:'draft',label:'Draft',children:[]}]},
 {id:'assets',label:'Assets',children:[]}]});
export function directoryView(node, open, counts) {
 counts[node.id]=(counts[node.id]||0)+1;
 return h('section',{key:node.id,'data-node':node.id},[
  h('button',{'data-toggle':node.id,onclick:()=>open.toggle(node.id)},text(node.label)),
  h('span',{'data-count':node.id},text(String(counts[node.id]))),
  h('div',{'data-children':node.id},open.has(node.id)?node.children.map(n=>directoryView(n,open,counts)):[])]);
}
export function mountLegacy(host,data=fixture()) {
 const expanded=new Set(['root','docs']),counts={}; let root=document.createElement('div');host.append(root);
 const open={has:id=>expanded.has(id),toggle:id=>{expanded.has(id)?expanded.delete(id):expanded.add(id);draw()}};
 function draw(){root=patch(root,directoryView(data,open,counts))}
 draw();
 return {counts,get root(){return root},toggle:open.toggle,update:next=>{data=next;draw()},unmount:()=>root.remove()};
}
