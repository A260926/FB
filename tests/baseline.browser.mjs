import {assert,key} from './helpers.mjs';
export default async function(){
 await settle();assert(tree.findKey('leaf-159'),'fixture node loaded');
 await tree.findKey('tail').setActive();tree.findKey('leaf-2').setFocus();tree.setFocus();tree.element.scrollTop=0;await new Promise(r=>setTimeout(r,150));await settle();
 assert(document.activeElement===tree.element,'container holds DOM focus');
 assert(snapshot().descendantExists,'visible focus resolves to row');
 assert(tree.getSelectedNodes().map(n=>n.key).join(',')==='leaf-2','selection fixture');
 await key('ArrowDown');assert(tree.focusNode.key==='leaf-3','production key navigation');
 tree.findKey('branch').setFocus();await tree.findKey('branch').setExpanded(false,{immediate:true});await settle();
 assert(tree.focusNode.key==='branch'&&!tree.findKey('leaf-2')._rowElem,'production collapse removes descendant rows');
 assert(tree.activeNode.key==='leaf-3','activation retained');
 return {markers:['TREE_BASELINE_LOAD_SELECTION','TREE_BASELINE_KEYNAV','TREE_BASELINE_COLLAPSE_RENDER'],snapshot:snapshot()};
}
