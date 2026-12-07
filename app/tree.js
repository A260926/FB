import {h,text,patch} from '../vendor/superfine/index.js';
import {component,mount} from '../components.js';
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

// ---------------------------------------------------------------------------
// Stateful recursive directory.
//
// Every directory node is one component instance keyed by its node id inside
// its parent's child list. Its open/closed boolean lives in the instance
// closure (and is mirrored in a per-directory Map so the state survives a
// remount after an ancestor collapses). Toggling a node calls only that
// instance's ctx.invalidate(), so ancestor and sibling render functions are
// never re-run. The data-node/data-toggle/data-count markers and the
// h/text/patch DOM chain are unchanged.
// ---------------------------------------------------------------------------

const INITIAL_OPEN = new Set(['root','docs']);

function DirectoryNode(ctx) {
 let renders = 0;
 let expanded = null; // initialized on the first render from the per-directory store/default
 return (props) => {
  if (expanded === null) {
   expanded = props.openStore.has(props.node.id)
    ? props.openStore.get(props.node.id)
    : INITIAL_OPEN.has(props.node.id);
  }
  renders += 1;
  const node = props.node;
  return h('section',{key:node.id,'data-node':node.id},[
   h('button',{'data-toggle':node.id,onclick:()=>{
    expanded=!expanded;
    props.openStore.set(node.id,expanded);
    ctx.invalidate();
   }},text(node.label)),
   h('span',{'data-count':node.id},text(String(renders))),
   h('div',{'data-children':node.id},expanded
    ? node.children.map(child=>component(DirectoryNode,child.id,{node:child,openStore:props.openStore}))
    : [])]);
 };
}

export function mountDirectory(host,data=fixture()) {
 // Per-directory expansion memory keyed by node id. It survives a node's
 // component being unmounted when an ancestor collapses and remounted later;
 // each live node still keeps its own render count and invalidates only itself.
 const openStore = new Map();
 const app = mount(host,component(DirectoryNode,data.id,{node:data,openStore}));
 return {
  update(next=fixture()){
   app.update(component(DirectoryNode,next.id,{node:next,openStore}));
  },
  flush(){return app.flush()},
  unmount(){app.unmount()},
 };
}
