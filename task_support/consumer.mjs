import {mountDesk} from '../app/desk.mjs';
import {createAsyncCut} from '../app/async-cut.mjs';
const tick=()=>new Promise(r=>setTimeout(r,0));
export async function run(check){
 const host=document.createElement('section');document.body.append(host);let resolve,reject,calls=0,payload;
 const write=p=>{calls++;payload=p;return new Promise((a,b)=>{resolve=a;reject=b;});};
 const desk=await mountDesk(host,{write}),e=desk.editor;
 e.element?.focus?.();desk.element.focus();e.setSelectedRange([6,11]);
 const p=desk.cut();check(calls,1,'write immediately in activation');check(payload['text/plain'],'bravo','captured selected plain');check(payload['text/html'].includes('<strong>bravo</strong>'),true,'captured selected rich');check(desk.cutter.state(),'writing','pending state');check(e.getDocument().toString(),'Alpha bravo charlie\nSecond line\n','not predeleted');
 check((await desk.cut()).status,'busy','no concurrent external write');check(calls,1,'one external write');e.setSelectedRange([19,25]);resolve();check((await p).status,'cut','successful original cut');
 check(e.getDocument().toString(),'Alpha  charlie\nSecond line\n','deleted original not current range');check(Array.from(e.getSelectedRange()),[14,20],'current selection mapped');
 e.undo();check(e.getDocument().toString(),'Alpha bravo charlie\nSecond line\n','single undo restores');check(Array.from(e.getSelectedRange()),[19,25],'undo restores latest precommit selection');check(e.canRedo(),true,'redo available');
 e.setSelectedRange([0,5]);const failure=desk.cut().then(()=>null,e=>e);const denied=new Error('denied');reject(denied);check((await failure)===denied,true,'original error object');check(e.canRedo(),true,'failed write preserves redo');
 e.setSelectedRange([6,11]);const stale=desk.cut();e.recordUndoEntry('other edit');e.setSelectedRange([0,0]);e.insertString('x');e.undo();resolve();check((await stale).status,'copied','ABA cannot regain delete qualification');check(e.getDocument().toString(),'Alpha bravo charlie\nSecond line\n','ABA text preserved');
 desk.dispose();host.remove();
 const root=document.createElement('section');document.body.append(root);const other=await mountDesk(root),editor=other.editor;other.cutter.dispose();let release;const c=createAsyncCut({element:other.element,write:()=>new Promise(r=>release=r)});
 other.element.focus();editor.setSelectedRange([6,11]);const q=c.cut();const input=document.createElement('input');document.body.append(input);input.value='outside';input.focus();input.setSelectionRange(1,4);release();check((await q).status,'cut','blur alone keeps eligibility');check(document.activeElement===input,true,'preserve outside focus');check([input.selectionStart,input.selectionEnd],[1,4],'preserve outside selection');
 c.dispose();check(c.state(),'disposed','disposed final');other.dispose();root.remove();input.remove();await tick();
}
