import autocomplete from '../.generated/wrapper.js';
import {render} from 'preact';
export const settle=()=>new Promise(r=>setTimeout(r,30));
export function input(el,text){el.value=text;el.dispatchEvent(new Event('input',{bubbles:true}));}
export function key(el,code){el.dispatchEvent(new KeyboardEvent('keydown',{bubbles:true,cancelable:true,keyCode:code,which:code}));}
export async function run(check){
 const host=document.createElement('div');document.body.append(host);
 const direct=document.createElement('div');host.append(direct);const confirmations=[];
 autocomplete({element:direct,id:'city',source:['Paris','Parma','London'],onConfirm:x=>confirmations.push(x),confirmOnBlur:false});
 await settle();const field=direct.querySelector('#city');field.focus();input(field,'Par');await settle();
 check(direct.querySelectorAll('[role=option]').length===2,'array source filters real suggestions');
 check(field.getAttribute('aria-expanded')==='true','rendered menu expanded');
 key(field,40);await settle();
 check(document.activeElement===direct.querySelector('[role=option]'),'keyboard focuses real option');
 key(document.activeElement,13);await settle();
 check(confirmations.length===1&&confirmations[0]==='Paris','Enter uses production confirmation');
 check(field.value==='Paris','confirmation updates input');
 check(field.getAttribute('aria-expanded')==='false','confirmation closes list');
 const form=document.createElement('form');form.innerHTML='<label for="port">Port</label><select id="port" name="port"><option value="" selected>Choose</option><option value="FR">Paris</option><option value="IT">Parma</option></select>';
 host.append(form);const select=form.querySelector('select');autocomplete.enhanceSelectElement({selectElement:select,confirmOnBlur:false});await settle();
 const enhanced=form.querySelector('input:not([readonly])');
 check(select.id==='port-select'&&select.style.display==='none','wrapper retains hidden native select');
 check(enhanced.name==='','query has no submitted name');
 enhanced.focus();input(enhanced,'Par');await settle();form.querySelectorAll('[role=option]')[1].click();await settle();
 check(select.value==='IT','click commits native value via default adapter');
 check(enhanced.value==='Parma','label remains display value');
 check(new FormData(form).get('port')==='IT','native FormData consumes selected identity');
 check(new FormData(form).getAll('port').length===1,'no duplicate form field');
 const asyncHost=document.createElement('div');host.append(asyncHost);let publish;
 autocomplete({element:asyncHost,id:'async-city',source:(q,done)=>{publish=done;},confirmOnBlur:false});await settle();
 const asyncInput=asyncHost.querySelector('#async-city');asyncInput.focus();input(asyncInput,'Pa');await settle();
 check(typeof publish==='function','source callback invoked through real input event');
 publish(['Paris']);await settle();check(asyncHost.querySelectorAll('[role=option]').length===1,'deferred callback renders first list');
 publish(['Paris','Parma']);await settle();check(asyncHost.querySelectorAll('[role=option]').length===2,'same callback can replace current list');
 await new Promise(r=>setTimeout(r,1500));
 const statuses=[...asyncHost.querySelectorAll('[role=status]')].map(x=>x.textContent).join(' ');
 check(statuses.includes('2 results'),'real Status debounced live text reflects list');
 render(null,direct);render(null,form.querySelector('div'));render(null,asyncHost);host.remove();
 return 'CHECK_BASELINE: input/keyboard/select/FormData/deferred-results/live-status verified';
}
