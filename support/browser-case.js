(async()=>{
const lines=[];let count=0;
function check(ok,message){if(!ok)throw Error(message);count++;lines.push('PASS '+message);}
try{
const {install,uninstall}=appRequire('/src/index.ts');
const fixture=document.getElementById('fixture');
fixture.innerHTML='<button id="single">Single</button><button id="seq">Sequence</button><textarea id="edit"></textarea><button id="scoped" data-hotkey-scope="edit">Scoped</button>';
const single=document.getElementById('single'),seq=document.getElementById('seq'),edit=document.getElementById('edit'),scoped=document.getElementById('scoped');
const clicks=[];for(const e of [single,seq,scoped])e.addEventListener('click',()=>clicks.push(e.id));
function key(target,k,extra={}){const e=new KeyboardEvent('keydown',{key:k,bubbles:true,cancelable:true,...extra});target.dispatchEvent(e);return e;}
install(single,'Control+j');const e=key(document.body,'j',{ctrlKey:true});check(clicks.join(',')==='single'&&e.defaultPrevented,'global shortcut clicks and prevents default');
install(scoped,'Control+k');edit.focus();key(edit,'k',{ctrlKey:true});check(clicks.join(',')==='single,scoped','scoped textarea shortcut uses real input');
install(seq,'g i');document.body.focus();let firedPath;seq.addEventListener('hotkey-fire',e=>firedPath=e.detail.path.join(' '));key(document.body,'g');key(document.body,'i');check(clicks.at(-1)==='seq'&&firedPath==='g i','two-key sequence reports exact path');
uninstall(single);const before=clicks.length;key(document.body,'j',{ctrlKey:true});check(clicks.length===before,'uninstall removes a normal binding');
for(const el of [seq,scoped])uninstall(el);
lines.push('BASELINE PASS assertions='+count);
}catch(e){lines.push('FAIL '+e.stack);}
document.getElementById('results').textContent=lines.join('\n');
})();
