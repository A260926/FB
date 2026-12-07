import {createWorkspace} from '../src/workspace.js';
export async function run(check){
 const input=await(await fetch('/fixtures/documents.json')).json(),w=createWorkspace(input),a=w.document('A'),b=w.document('B');
 w.transaction('AB',()=>{a.rename('A-1','AA');w.transaction('inner',()=>b.rename('B-1','BB'));});
 const id=w.history('A').undo[0];check(id===w.history('B').undo[0],'shared identity');b.rename('B-1','block');
 const snapshot=JSON.stringify([...w.documents].map(([id,d])=>d.model));check(w.undo('A')==='blocked','blocked linked undo');
 check(snapshot===JSON.stringify([...w.documents].map(([id,d])=>d.model)),'blocked no mutation');
 check(w.undo('B')==='undone'&&w.undo('A')==='undone','unblock');
 check(a.card('A-1').title==='A card'&&b.card('B-1').title==='B card','linked restoration');
 check(w.redo('B')==='redone'&&w.history('A').undo[0]===id,'redo either participant');
}
