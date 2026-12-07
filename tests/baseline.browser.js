import {createWorkspace} from '../src/workspace.js';
export async function run(check){
 const input=await(await fetch('/fixtures/documents.json')).json(),ws=createWorkspace(input),a=ws.document('A'),b=ws.document('B');
 const original=a.card('A-1'),events=[];ws.subscribe(e=>events.push(e.id));a.edit('A-1','new A',31,47);
 check(original.title==='new A'&&original.x===31&&original.revision===1,'composite execute and interceptor');
 check(events.join(',')==='A','one upstream dirty publication per composite');
 check(a.stack._stack.length===4,'pre/core/post/interceptor recorded');
 check(ws.undo('A')==='undone'&&original.title==='A card'&&original.x===10&&original.revision===0,'real grouped undo');
 check(ws.redo('A')==='redone'&&original.title==='new A'&&original.revision===1,'redo does not rerun hooks');
 check(a.stack._stack.length===4&&a.card('A-1')===original,'history and object identity stable');
 check(b.card('B-1').title==='B card'&&!b.stack.canUndo(),'independent document untouched');
 b.rename('B-1','local B');ws.undo('A');check(b.card('B-1').title==='local B'&&b.stack.canUndo(),'independent histories');
 document.getElementById('view').textContent=JSON.stringify(a.model);check(document.getElementById('view').textContent.includes('A card'),'DOM reflects restored model');
 return {documents:ws.documents.size,actions:4};
}
