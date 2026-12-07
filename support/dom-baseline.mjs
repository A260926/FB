import assert from 'node:assert/strict';
import {window,load} from './load-dom.mjs';
const {install,uninstall,SequenceTracker}=load('/src/index.ts');
let count=0;
function check(ok,message){assert.ok(ok,message);count++;console.log('PASS '+message);}
function key(target,k,extra={}){const e=new KeyboardEvent('keydown',{key:k,bubbles:true,cancelable:true,composed:true,...extra});target.dispatchEvent(e);return e;}
try{
 document.body.innerHTML='<button id="single">Single</button><button id="seq">Sequence</button><textarea id="edit"></textarea><button id="scoped" data-hotkey-scope="edit">Scoped</button><button id="cancel">Cancel</button>';
 const single=document.getElementById('single'),seq=document.getElementById('seq'),edit=document.getElementById('edit'),scoped=document.getElementById('scoped'),cancel=document.getElementById('cancel');
 const clicks=[];for(const e of [single,seq,scoped,cancel])e.addEventListener('click',()=>clicks.push(e.id));
 install(single,'Control+j');const e=key(document.body,'j',{ctrlKey:true});check(clicks.join(',')==='single'&&e.defaultPrevented,'global shortcut clicks and prevents default');
 key(edit,'j',{ctrlKey:true});check(clicks.join(',')==='single','unscoped shortcut leaves textarea input protected');
 install(scoped,'Control+k');edit.focus();key(edit,'k',{ctrlKey:true});check(document.activeElement===edit&&clicks.at(-1)==='scoped','scoped textarea command uses actual input focus');
 install(seq,'g i');let firedPath;seq.addEventListener('hotkey-fire',e=>firedPath=e.detail.path.join(' '));key(document.body,'g');key(document.body,'i');check(clicks.at(-1)==='seq'&&firedPath==='g i','sequence emits exact path and clicks once');
 install(cancel,'Control+x');cancel.addEventListener('hotkey-fire',e=>e.preventDefault());let before=clicks.length;key(document.body,'x',{ctrlKey:true});check(clicks.length===before,'cancelled hotkey-fire suppresses action');
 uninstall(single);before=clicks.length;key(document.body,'j',{ctrlKey:true});check(clicks.length===before,'uninstall removes a normal binding');
 key(document.body,'g');await new Promise(r=>setTimeout(r,1520));before=clicks.length;key(document.body,'i');check(clicks.length===before,'existing 1500ms sequence timeout clears prefix');
 for(const el of [seq,scoped,cancel])uninstall(el);

 // ---- Shadow DOM / slot / input attribution (happy-dom; the authoritative
 // native-shadow coverage is support/browser-case.js under real Chrome) ----
 const shadowClicks=[];
 const track=el=>el.addEventListener('click',()=>shadowClicks.push(el.id));
 document.body.innerHTML='<div id="host-a"></div><div id="host-b"></div><textarea id="doc-editor"></textarea><button id="doc-k" data-hotkey-scope="doc-editor">Doc K</button><button id="slot-k" data-hotkey-scope="light-editor">Slot K</button><div id="rich" contenteditable="true"><span id="rich-span">x</span><span id="island" contenteditable="false"><span id="island-inner">y</span></span></div><button id="rich-k" data-hotkey-scope="rich">Rich K</button><button id="global-j2">Global J2</button>';
 const hostA=document.getElementById('host-a'),hostB=document.getElementById('host-b');
 const rootA=hostA.attachShadow({mode:'open'});
 rootA.innerHTML='<textarea id="editor"></textarea><button id="a-k" data-hotkey-scope="editor">A K</button><button id="a-gi" data-hotkey-scope="editor">A gi</button><div id="deep"></div>';
 const aEditor=rootA.querySelector('textarea#editor'),aK=rootA.getElementById('a-k'),aGi=rootA.getElementById('a-gi');
 const rootA2=rootA.getElementById('deep').attachShadow({mode:'open'});
 rootA2.innerHTML='<textarea id="editor"></textarea><button id="a2-k" data-hotkey-scope="editor">A2 K</button>';
 const a2Editor=rootA2.querySelector('textarea#editor'),a2K=rootA2.getElementById('a2-k');
 const rootB=hostB.attachShadow({mode:'open'});
 rootB.innerHTML='<textarea id="editor"></textarea><button id="b-k" data-hotkey-scope="editor">B K</button><button id="b-gi" data-hotkey-scope="editor">B gi</button><slot></slot>';
 const bEditor=rootB.querySelector('textarea#editor'),bK=rootB.getElementById('b-k'),bGi=rootB.getElementById('b-gi');
 const lightEditor=document.createElement('textarea');lightEditor.id='light-editor';hostB.append(lightEditor);
 const docEditor=document.getElementById('doc-editor'),docK=document.getElementById('doc-k');
 const slotK=document.getElementById('slot-k'),richK=document.getElementById('rich-k');
 const richSpan=document.getElementById('rich-span'),islandInner=document.getElementById('island-inner');
 const globalJ2=document.getElementById('global-j2');
 const bind=(el,hotkey)=>{install(el,hotkey);track(el);};
 bind(aK,'Control+k');bind(aGi,'g i');bind(a2K,'Control+k');bind(bK,'Control+k');bind(bGi,'g i');
 bind(docK,'Control+k');bind(slotK,'Control+k');bind(richK,'Control+k');bind(globalJ2,'Control+j');
 const hint=new SequenceTracker();document.addEventListener('keydown',ev=>hint.registerKeypress(ev));

 let s=shadowClicks.length;let ev=key(aEditor,'k',{ctrlKey:true});
 check(shadowClicks.slice(s).join(',')==='a-k'&&ev.defaultPrevented&&ev.composedPath()[0]===aEditor,'shadow A same-id editor reaches only its own root button via composed path');
 s=shadowClicks.length;key(a2Editor,'k',{ctrlKey:true});check(shadowClicks.slice(s).join(',')==='a2-k','nested shadow root keeps its own same-id button');
 s=shadowClicks.length;key(bEditor,'k',{ctrlKey:true});check(shadowClicks.slice(s).join(',')==='b-k','shadow B same-id editor isolated from A/A2/Document');
 s=shadowClicks.length;key(docEditor,'k',{ctrlKey:true});check(shadowClicks.slice(s).join(',')==='doc-k','document editor matches document-scoped button');
 s=shadowClicks.length;key(lightEditor,'k',{ctrlKey:true});check(shadowClicks.slice(s).join(',')==='slot-k','slotted light DOM input root is Document and matches the document button');
 s=shadowClicks.length;ev=key(richSpan,'k',{ctrlKey:true});check(shadowClicks.slice(s).join(',')==='rich-k'&&ev.composedPath()[0]===richSpan,'span inside contenteditable uses nearest explicit host id');
 s=shadowClicks.length;ev=key(islandInner,'j',{ctrlKey:true});check(shadowClicks.slice(s).join(',')==='global-j2'&&ev.defaultPrevented,'contenteditable=false island is non-input and uses global action');
 s=shadowClicks.length;key(aEditor,'g');key(bEditor,'i');check(shadowClicks.slice(s).length===0&&hint.sequence==='i','cross-input g(A)->i(B) prefix is dropped; exported tracker keeps only new key');
 s=shadowClicks.length;key(bEditor,'g');ev=key(bEditor,'i');check(shadowClicks.slice(s).join(',')==='b-gi'&&ev.defaultPrevented,'fresh g i inside B completes the B-scoped sequence with prevention');
 const mover=document.createElement('textarea');mover.id='editor';rootA.append(mover);
 hint.reset();s=shadowClicks.length;key(mover,'g');rootB.append(mover);key(mover,'i');
 check(shadowClicks.slice(s).length===0&&hint.sequence==='i','same input moved to another root invalidates the old sequence prefix');
 s=shadowClicks.length;key(mover,'g');key(mover,'i');check(shadowClicks.slice(s).join(',')==='b-gi','post-move sequence restarts in the new root and fires B button');
 for(const el of [aK,aGi,a2K,bK,bGi,docK,slotK,richK,globalJ2])uninstall(el);
 s=shadowClicks.length;for(const t of [aEditor,bEditor,docEditor,lightEditor,richSpan,islandInner]){key(t,'k',{ctrlKey:true});key(t,'g');key(t,'i');}
 check(shadowClicks.length===s,'uninstall of shadow bindings leaves no triggerable actions');

 console.log('DOM BASELINE PASS assertions='+count);
}finally{await window.happyDOM.close();}
