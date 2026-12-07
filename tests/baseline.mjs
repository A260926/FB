import {mountDesk} from '../app/desk.mjs';
export async function run(check){
 const host=document.createElement('section');document.body.append(host);const desk=await mountDesk(host);const e=desk.editor;
 check(e.getDocument().toString(),'Alpha bravo charlie\nSecond line\n','actual parsed document');
 desk.element.focus();e.setSelectedRange([6,11]);check(Array.from(e.getSelectedRange()),[6,11],'model selection');
 let payload;await desk.copySelection(p=>{payload=p;});check(payload['text/plain'],'bravo','copy selected');check(payload['text/html'].includes('<strong>bravo</strong>'),true,'format retained');
 check(e.getDocument().toString().includes('bravo'),true,'copy non destructive');
 e.recordUndoEntry('baseline cut');e.deleteInDirection('backward');check(e.getDocument().toString(),'Alpha  charlie\nSecond line\n','real delete');
 check(e.canUndo(),true,'undo recorded');e.undo();check(e.getDocument().toString(),'Alpha bravo charlie\nSecond line\n','undo document');check(Array.from(e.getSelectedRange()),[6,11],'undo range');
 check(e.canRedo(),true,'redo retained');e.redo();check(e.getDocument().toString(),'Alpha  charlie\nSecond line\n','redo document');
 desk.dispose();check(host.childElementCount,0,'app cleanup');host.remove();return {checks:12,text:payload['text/plain'],history:'undo-redo'};
}
