// A control-flow recorder, deliberately not a browser DOM emulator.
export function recordRoot() {
  const root={children:[],replaceChildren(...nodes){for(const n of this.children)n.parent=null;this.children=nodes;for(const n of nodes)n.parent=this},get textContent(){return this.children.map(n=>n.textContent).join('')}};
  return root;
}
export function recordResource(text,dispose=()=>{}) {
  const node={textContent:text,parent:null,remove(){if(this.parent){const p=this.parent;this.parent=null;p.children=p.children.filter(n=>n!==this)}}};
  return {node,dispose:async()=>{await dispose();node.remove()}};
}
