import assert from 'node:assert/strict';
import {window,load} from './load-dom.mjs';
const {install,uninstall}=load('/src/index.ts');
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
 console.log('DOM BASELINE PASS assertions='+count);
}finally{await window.happyDOM.close();}
