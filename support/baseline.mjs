import './register.mjs';
import assert from 'node:assert/strict';
import {setupDOM} from './dom.mjs';
const env=setupDOM();
const {Schema}=await import('prosemirror-model');
const {EditorState,TextSelection}=await import('prosemirror-state');
const {EditorView,Decoration,DecorationSet}=await import('prosemirror-view');
const schema=new Schema({nodes:{doc:{content:'block+'},paragraph:{group:'block',content:'inline*',toDOM:()=>['p',0]},blockquote:{group:'block',content:'block+',toDOM:()=>['blockquote',0]},text:{group:'inline'}}});
const p=t=>schema.nodes.paragraph.create(null,schema.text(t));
const doc=schema.nodes.doc.create(null,[p('before'),schema.nodes.blockquote.create(null,[p('hidden one'),schema.nodes.blockquote.create(null,p('hidden nested'))]),p('after')]);
let state=EditorState.create({doc,selection:TextSelection.create(doc,1)});
const hosts=[document.createElement('div'),document.createElement('div')];hosts.forEach(h=>document.body.append(h));
let nodeMounts=0,nodeDestroys=0;
const views=hosts.map(h=>new EditorView(h,{state,nodeViews:{blockquote(node){
 nodeMounts++;const dom=document.createElement('blockquote'),contentDOM=document.createElement('div');dom.append(contentDOM);
 return {dom,contentDOM,update(next){return next.type===node.type},destroy(){nodeDestroys++}};
}}}));
try{
 const view=views[0];assert.equal(view.state.doc.textContent,'beforehidden onehidden nestedafter');
 const blockStart=8,blockEnd=8+doc.child(1).nodeSize;
 let decorations=DecorationSet.create(doc,[Decoration.node(blockStart,blockEnd,{class:'outline-candidate'})]);
 view.setProps({decorations:()=>decorations});assert.equal(hosts[0].querySelectorAll('blockquote').length,2);
 assert.ok(hosts[0].textContent.includes('hidden nested'));
 const at=view.domAtPos(10);assert.equal(view.posAtDOM(at.node,at.offset),10);
 const tr=state.tr.insertText('X',2);state=state.apply(tr);decorations=decorations.map(tr.mapping,state.doc);
 views.forEach(v=>v.updateState(state));
 assert.equal(decorations.find()[0].from,blockStart+1);assert.equal(views[0].state.doc,views[1].state.doc);
 assert.equal(hosts[0].textContent,hosts[1].textContent);assert.equal(view.state.doc.textContent,'bXeforehidden onehidden nestedafter');
 assert.equal(nodeMounts,4);assert.equal(nodeDestroys,0);console.log('NORMAL_VIEW_MAPPING_OK');
 console.log('NORMAL_CUSTOM_NODEVIEW_OK');
 assert.equal(typeof view.setFoldedNodes,'undefined');
 console.log('CURRENT_FULL_SUBTREE_RENDERED');
 console.log(JSON.stringify({views:2,sharedDoc:views[0].state.doc===views[1].state.doc,renderedNestedContainers:hosts[0].querySelectorAll('blockquote').length,foldAPI:false,mappedContainerStart:decorations.find()[0].from}));
 console.log('BASELINE_A4503_OK');
}finally{views.forEach(v=>v.destroy());assert.equal(nodeDestroys,4);await env.close()}
