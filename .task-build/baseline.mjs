import assert from 'node:assert/strict';
import {Schema} from 'prosemirror-model';
import {EditorState, TextSelection, Plugin} from 'prosemirror-state';
import * as hist from 'prosemirror-history';
export function runBaseline() {
 const schema=new Schema({nodes:{doc:{content:'paragraph+'},paragraph:{content:'text*'},text:{}}});
 const doc=schema.node('doc',null,[schema.node('paragraph',null,schema.text('ab'))]);
 const h=hist.history();let s=EditorState.create({schema,doc,plugins:[h]});
 s=s.apply(s.tr.setSelection(TextSelection.create(s.doc,3,1)));
 const original=s.selection.toJSON();
 s=s.apply(hist.closeHistory(s.tr).insertText('X',3).setTime(1000));
 assert.equal(s.doc.textContent,'abX');assert.equal(hist.undoDepth(s),1);
 s=s.apply(s.tr.insertText('R',1).setMeta('addToHistory',false));
 assert.equal(s.doc.textContent,'RabX');
 assert.ok(hist.undo(s,tr=>s=s.apply(tr)));assert.equal(s.doc.textContent,'Rab');
 assert.equal(s.selection.anchor,original.anchor+1);assert.equal(s.selection.head,original.head+1);
 assert.equal(hist.undoDepth(s),0);assert.equal(hist.redoDepth(s),1);
 assert.ok(hist.redo(s,tr=>s=s.apply(tr)));assert.equal(s.doc.textContent,'RabX');
 console.log('BASELINE_NORMAL text=RabX undo=1 selection_direction=backward');
 assert.ok(hist.undo(s,tr=>s=s.apply(tr)));
 s=s.apply(s.tr.insertText('Y',s.doc.content.size-1).setTime(2000));
 assert.equal(s.doc.textContent,'RabY');assert.equal(hist.redoDepth(s),0);
 console.log('BASELINE_MISSING branching_api='+ (typeof hist.redoBranches==='undefined'?'absent':'present')+' divergent_edit_clears_redo=1');
 let appended=false;const append=new Plugin({appendTransaction(trs,old,next){
  if(trs.some(tr=>tr.getMeta('appendMe'))){appended=true;return next.tr.insertText('!',next.doc.content.size-1);}
 }});
 let p=EditorState.create({schema,doc,plugins:[hist.history(),append]});
 p=p.applyTransaction(p.tr.insertText('C',3).setMeta('appendMe',true)).state;
 assert.ok(appended);assert.equal(p.doc.textContent,'abC!');assert.equal(hist.undoDepth(p),1);
 assert.ok(hist.undo(p,tr=>p=p.apply(tr)));assert.equal(p.doc.textContent,'ab');
 console.log('BASELINE_APPEND text=ab undo=0 appended_event=1');
}
