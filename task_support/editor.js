import Trix from '../src/trix/trix.js';
export {Trix};
export const tick=()=>new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
export async function createEditor(html=''){
 await customElements.whenDefined('trix-editor');
 const host=document.createElement('section'),input=document.createElement('input'),element=document.createElement('trix-editor');
 input.type='hidden';input.id='content-'+crypto.randomUUID();input.value=html;element.setAttribute('input',input.id);
 host.append(input,element);document.body.append(host);await tick();
 if(!element.editor)throw Error('Trix editor did not initialize');
 element.focus();return {host,element,input,editor:element.editor,close(){host.remove();}};
}
export async function pasteHTML(element,html){
 const data=new DataTransfer();data.setData('text/html',html);data.setData('text/plain','clipboard fallback');
 const paste=new ClipboardEvent('paste',{clipboardData:data,bubbles:true,cancelable:true});element.dispatchEvent(paste);
 if(!paste.defaultPrevented)element.dispatchEvent(new InputEvent('beforeinput',{inputType:'insertFromPaste',dataTransfer:data,bubbles:true,cancelable:true}));
 await tick();
}
